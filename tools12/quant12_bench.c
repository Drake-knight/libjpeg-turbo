/*
 * quant12_bench.c - microbenchmark: C quantize() vs. jsimd12_quantize_avx2()
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Unlike the WITH_PROFILE build of the library, which calls getTime() (i.e.
 * gettimeofday(), with microsecond resolution) around every 64-coefficient
 * block, this program times many blocks per clock read, so it measures the
 * throughput of the quantization algorithm itself.
 *
 * The input blocks are real DCT outputs:  the image (a binary PPM with any
 * maxval) is rescaled to 12 bits, converted to YCbCr, chroma is 2x2-averaged
 * (4:2:0), and a pool of blocks sampled evenly across the image is passed
 * through the library's own convsamp() and 12-bit forward DCT.  The divisor
 * tables are produced by the library's own start_pass_fdctmgr() for the given
 * quality (baseline tables, as with TurboJPEG.)  The pool is large enough that
 * the branch predictor cannot memorize the C implementation's branch pattern.
 *
 * Usage: quant12_bench <image.ppm> <quality> <islow|ifast> [pool_blocks]
 */

#define BITS_IN_JSAMPLE  12
#include "jcdctmgr.c"

#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#include <sys/time.h>
#endif

EXTERN(void) jsimd12_quantize_avx2(JCOEFPTR coef_block, DCTELEM *divisors,
                                   DCTELEM *workspace);

static double now(void)
{
#ifdef _WIN32
  LARGE_INTEGER f, t;
  QueryPerformanceFrequency(&f);  QueryPerformanceCounter(&t);
  return (double)t.QuadPart / (double)f.QuadPart;
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static int cmp_double(const void *a, const void *b)
{
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

static J12SAMPLE *load_ppm(const char *path, int *w, int *h)
{
  FILE *f = fopen(path, "rb");
  int maxval, x, n;
  long i, npix;
  J12SAMPLE *img;
  unsigned char *raw;
  if (!f || fscanf(f, "P6 %d %d %d", w, h, &maxval) != 3 || fgetc(f) < 0) {
    fprintf(stderr, "cannot read %s (binary PPM required)\n", path);
    exit(1);
  }
  npix = (long)*w * *h * 3;
  n = maxval > 255 ? 2 : 1;
  raw = (unsigned char *)malloc(npix * n);
  img = (J12SAMPLE *)malloc(npix * sizeof(J12SAMPLE));
  if (!raw || !img || fread(raw, n, npix, f) != (size_t)npix) {
    fprintf(stderr, "short read\n");  exit(1);
  }
  for (i = 0; i < npix; i++) {
    x = n == 2 ? (raw[2 * i] << 8) | raw[2 * i + 1] : raw[i];
    img[i] = (J12SAMPLE)(((long)x * 4095 + maxval / 2) / maxval);
  }
  free(raw);  fclose(f);
  return img;
}

static void get_divisors(int quality, J_DCT_METHOD method,
                         DCTELEM divisors[2][DCTSIZE2])
{
  struct jpeg_compress_struct cinfo;
  struct jpeg_error_mgr jerr;
  my_fdct_ptr fdct;

  cinfo.err = jpeg_std_error(&jerr);
  jpeg_create_compress(&cinfo);
  cinfo.data_precision = 12;
  cinfo.in_color_space = JCS_RGB;
  cinfo.input_components = 3;
  jpeg_set_defaults(&cinfo);
  jpeg_set_quality(&cinfo, quality, TRUE);
  cinfo.dct_method = method;
  _jinit_forward_dct(&cinfo);
  cinfo.fdct->start_pass(&cinfo);
  fdct = (my_fdct_ptr)cinfo.fdct;
  memcpy(divisors[0], fdct->divisors[0], sizeof(DCTELEM) * DCTSIZE2);
  memcpy(divisors[1], fdct->divisors[1], sizeof(DCTELEM) * DCTSIZE2);
  jpeg_destroy_compress(&cinfo);
}

int main(int argc, char **argv)
{
  int w, h, quality, ifast, pool, cw, ch, b, i, r, x, y;
  J12SAMPLE *rgb, *plane[3];
  DCTELEM divisors[2][DCTSIZE2], *ws;
  unsigned char *tbl;
  JCOEF *out_c, *out_s;
  long nyb, ncb, total, zeros = 0, k;
  double tc[9], ts[9], t0, passes_d, ns_c, ns_s, gtod;
  int passes;
#ifndef _WIN32
  struct timeval tv;
#endif

  if (argc < 4) {
    fprintf(stderr, "usage: %s image.ppm quality islow|ifast [pool]\n",
            argv[0]);
    return 1;
  }
  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  quality = atoi(argv[2]);
  ifast = !strcmp(argv[3], "ifast");
  pool = argc > 4 ? atoi(argv[4]) : 4096;

  rgb = load_ppm(argv[1], &w, &h);
  cw = w / 2;  ch = h / 2;
  plane[0] = (J12SAMPLE *)malloc((long)w * h * sizeof(J12SAMPLE));
  plane[1] = (J12SAMPLE *)malloc((long)cw * ch * sizeof(J12SAMPLE));
  plane[2] = (J12SAMPLE *)malloc((long)cw * ch * sizeof(J12SAMPLE));
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++) {
      const J12SAMPLE *p = rgb + ((long)y * w + x) * 3;
      plane[0][(long)y * w + x] = (J12SAMPLE)
        (0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2] + 0.5);
    }
  for (y = 0; y < ch; y++)
    for (x = 0; x < cw; x++) {
      double cb = 0, cr = 0;
      int dy, dx;
      for (dy = 0; dy < 2; dy++)
        for (dx = 0; dx < 2; dx++) {
          const J12SAMPLE *p = rgb + ((long)(2 * y + dy) * w + 2 * x + dx) * 3;
          cb += -0.16874 * p[0] - 0.33126 * p[1] + 0.5 * p[2] + 2048;
          cr += 0.5 * p[0] - 0.41869 * p[1] - 0.08131 * p[2] + 2048;
        }
      plane[1][(long)y * cw + x] = (J12SAMPLE)(cb / 4 + 0.5);
      plane[2][(long)y * cw + x] = (J12SAMPLE)(cr / 4 + 0.5);
    }

  nyb = (long)(w / 8) * (h / 8);
  ncb = (long)(cw / 8) * (ch / 8);
  total = nyb + 2 * ncb;
  ws = (DCTELEM *)malloc((size_t)pool * DCTSIZE2 * sizeof(DCTELEM));
  tbl = (unsigned char *)malloc(pool);
  out_c = (JCOEF *)malloc((size_t)pool * DCTSIZE2 * sizeof(JCOEF));
  out_s = (JCOEF *)malloc((size_t)pool * DCTSIZE2 * sizeof(JCOEF));

  /* Sample the pool evenly across all blocks (Y, Cb, Cr in proportion) and
     compute their DCT outputs with the library's convsamp() and FDCT. */
  for (b = 0; b < pool; b++) {
    long idx = (long)((double)b * total / pool);
    int comp = idx < nyb ? 0 : (idx < nyb + ncb ? 1 : 2);
    long bi = comp == 0 ? idx : (comp == 1 ? idx - nyb : idx - nyb - ncb);
    int pw = comp ? cw : w, bw = pw / 8;
    J12SAMPROW rows[DCTSIZE];
    for (i = 0; i < DCTSIZE; i++)
      rows[i] = plane[comp] + ((bi / bw) * 8 + i) * (long)pw;
    convsamp(rows, (JDIMENSION)((bi % bw) * 8), ws + (long)b * DCTSIZE2);
    if (ifast) jpeg12_fdct_ifast(ws + (long)b * DCTSIZE2);
    else jpeg12_fdct_islow(ws + (long)b * DCTSIZE2);
    tbl[b] = comp ? 1 : 0;
  }
  get_divisors(quality, ifast ? JDCT_IFAST : JDCT_ISLOW, divisors);

  /* correctness cross-check and zero fraction */
  for (b = 0; b < pool; b++) {
    quantize(out_c + (long)b * DCTSIZE2, divisors[tbl[b]],
             ws + (long)b * DCTSIZE2);
    jsimd12_quantize_avx2(out_s + (long)b * DCTSIZE2, divisors[tbl[b]],
                          ws + (long)b * DCTSIZE2);
  }
  if (memcmp(out_c, out_s, (size_t)pool * DCTSIZE2 * sizeof(JCOEF))) {
    printf("FAIL: C and AVX2 outputs differ\n");
    return 1;
  }
  for (k = 0; k < (long)pool * DCTSIZE2; k++) zeros += !out_c[k];

  /* choose the number of passes so that each timing takes ~0.25 s (C) */
  t0 = now();
  for (b = 0; b < pool; b++)
    quantize(out_c + (long)b * DCTSIZE2, divisors[tbl[b]],
             ws + (long)b * DCTSIZE2);
  passes_d = 0.25 / (now() - t0 + 1e-9);
  passes = passes_d < 1 ? 1 : (int)passes_d;

  for (r = 0; r < 9; r++) {
    void (*fn[2]) (JCOEFPTR, DCTELEM *, DCTELEM *) =
      { quantize, jsimd12_quantize_avx2 };
    double *dst[2] = { tc, ts };
    JCOEF *o[2] = { out_c, out_s };
    int v, p;
    for (v = 0; v < 2; v++) {
      void (*volatile f) (JCOEFPTR, DCTELEM *, DCTELEM *) = fn[v];
      t0 = now();
      for (p = 0; p < passes; p++)
        for (b = 0; b < pool; b++)
          f(o[v] + (long)b * DCTSIZE2, divisors[tbl[b]],
            ws + (long)b * DCTSIZE2);
      dst[v][r] = (now() - t0) / ((double)passes * pool);
    }
  }
  qsort(tc, 9, sizeof(double), cmp_double);
  qsort(ts, 9, sizeof(double), cmp_double);
  ns_c = tc[4] * 1e9;  ns_s = ts[4] * 1e9;

  /* cost of one getTime() clock read (gettimeofday() on Un*x and
     QueryPerformanceCounter() on Windows), which WITH_PROFILE builds perform
     around every block */
  t0 = now();
  for (i = 0; i < 2000000; i++) {
#ifdef _WIN32
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
#else
    gettimeofday(&tv, NULL);
#endif
  }
  gtod = (now() - t0) / 2000000 * 1e9;

  printf("%s q=%d %s pool=%d zeros=%.1f%% | C %.1f ns/blk %.0f Mcoef/s | "
         "AVX2 %.1f ns/blk %.0f Mcoef/s | speedup %.2fx | clock read %.1f ns\n",
         strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1], quality,
         ifast ? "ifast" : "islow", pool, 100.0 * zeros / ((double)pool * 64),
         ns_c, 64e3 / ns_c, ns_s, 64e3 / ns_s, ns_c / ns_s, gtod);
  return 0;
}
