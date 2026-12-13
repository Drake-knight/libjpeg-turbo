/*
 * conv12_bench.c - microbenchmark of the 12-bit color converters and h2v2
 *                  fancy upsampler
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 *   conv12_bench <rgbycc|yccrgb|upsample> <image.ppm>
 *
 * rgbycc and yccrgb time the color converters of two codec instances (one
 * with the SIMD extensions and one with JSIMD_FORCENONE=1) on the samples of
 * a PPM image (scaled to 12 bits; YCbCr planes are produced by the C
 * RGB-to-YCbCr converter.)  upsample times jsimd12_h2v2_fancy_upsample() and
 * a copy of the C h2v2_fancy_upsample() from jdsample.c (which is static) on
 * the Cb plane, subsampled 2:1 in both directions.  Two figures are given:
 * converting the whole image (data in main memory) and repeatedly converting
 * the same 8 rows (data in cache.)  Each figure is the median of 9 runs.
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include <time.h>

EXTERN(unsigned int) jsimd12_set_h2v2_fancy_upsample(j_decompress_ptr cinfo);
EXTERN(void) jsimd12_h2v2_fancy_upsample(j_decompress_ptr cinfo,
                                         jpeg_component_info *compptr,
                                         J12SAMPARRAY input_data,
                                         J12SAMPARRAY *output_data_ptr);

#define RUNS  9
#define PAD32(n)  (((n) + 31) & ~31)

static double now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}

static int cmpd(const void *a, const void *b)
{
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

static void setsimd(int simd)
{
  if (simd) unsetenv("JSIMD_FORCENONE");
  else setenv("JSIMD_FORCENONE", "1", 1);
}

static struct jpeg_error_mgr jerr;
static int w, h;
static J12SAMPROW *rgb, *plane[3];

static void load_ppm(const char *path)
{
  FILE *f = fopen(path, "rb");
  int maxval, bytes, y, x;
  unsigned char *row;
  if (!f || fscanf(f, "P6 %d %d %d", &w, &h, &maxval) != 3 || fgetc(f) < 0) {
    fprintf(stderr, "%s: not a binary PPM image\n", path);
    exit(1);
  }
  bytes = maxval > 255 ? 2 : 1;
  row = malloc((size_t)w * 3 * bytes);
  rgb = malloc(sizeof(J12SAMPROW) * h);
  for (y = 0; y < h; y++) {
    if (fread(row, (size_t)w * 3 * bytes, 1, f) != 1) exit(1);
    rgb[y] = malloc(sizeof(J12SAMPLE) * w * 3);
    for (x = 0; x < w * 3; x++) {
      long s = bytes == 2 ? (row[x * 2] << 8) | row[x * 2 + 1] : row[x];
      rgb[y][x] = (J12SAMPLE)(s * 4095 / maxval);
    }
  }
  free(row);
  fclose(f);
}

static void start_compress(struct jpeg_compress_struct *c, int simd)
{
  static unsigned char *buf;
  static unsigned long size;
  c->err = jpeg_std_error(&jerr);
  jpeg_create_compress(c);
  jpeg_mem_dest(c, &buf, &size);
  c->image_width = w;  c->image_height = h;
  c->input_components = 3;  c->in_color_space = JCS_EXT_RGB;
  c->data_precision = 12;
  jpeg_set_defaults(c);
  setsimd(simd);
  jpeg_start_compress(c, TRUE);
}

static unsigned char *jpegbuf;
static unsigned long jpegsize;

static void start_decompress(struct jpeg_decompress_struct *d, int simd)
{
  if (!jpegbuf) {
    struct jpeg_compress_struct c;
    J12SAMPLE row[16 * 3];
    J12SAMPROW rp[1] = { row };
    int y;
    memset(row, 0, sizeof(row));
    c.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&c);
    jpeg_mem_dest(&c, &jpegbuf, &jpegsize);
    c.image_width = 16;  c.image_height = 16;
    c.input_components = 3;  c.in_color_space = JCS_RGB;
    c.data_precision = 12;
    jpeg_set_defaults(&c);
    jpeg_start_compress(&c, TRUE);
    for (y = 0; y < 16; y++) jpeg12_write_scanlines(&c, rp, 1);
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
  }
  d->err = jpeg_std_error(&jerr);
  jpeg_create_decompress(d);
  jpeg_mem_src(d, jpegbuf, jpegsize);
  jpeg_read_header(d, TRUE);
  d->out_color_space = JCS_EXT_RGB;
  setsimd(simd);
  jpeg_start_decompress(d);
}

/* Copy of h2v2_fancy_upsample() from jdsample.c (12-bit instance) */
static void c_upsample(int max_v_samp_factor, JDIMENSION downsampled_width,
                       J12SAMPARRAY input_data, J12SAMPARRAY output_data)
{
  register J12SAMPROW inptr0, inptr1, outptr;
  register JLONG thiscolsum, lastcolsum, nextcolsum;
  register JDIMENSION colctr;
  int inrow, outrow, v;

  inrow = outrow = 0;
  while (outrow < max_v_samp_factor) {
    for (v = 0; v < 2; v++) {
      inptr0 = input_data[inrow];
      inptr1 = v == 0 ? input_data[inrow - 1] : input_data[inrow + 1];
      outptr = output_data[outrow++];
      thiscolsum = (*inptr0++) * 3 + (*inptr1++);
      nextcolsum = (*inptr0++) * 3 + (*inptr1++);
      *outptr++ = (J12SAMPLE)((thiscolsum * 4 + 8) >> 4);
      *outptr++ = (J12SAMPLE)((thiscolsum * 3 + nextcolsum + 7) >> 4);
      lastcolsum = thiscolsum;  thiscolsum = nextcolsum;
      for (colctr = downsampled_width - 2; colctr > 0; colctr--) {
        nextcolsum = (*inptr0++) * 3 + (*inptr1++);
        *outptr++ = (J12SAMPLE)((thiscolsum * 3 + lastcolsum + 8) >> 4);
        *outptr++ = (J12SAMPLE)((thiscolsum * 3 + nextcolsum + 7) >> 4);
        lastcolsum = thiscolsum;  thiscolsum = nextcolsum;
      }
      *outptr++ = (J12SAMPLE)((thiscolsum * 3 + lastcolsum + 8) >> 4);
      *outptr++ = (J12SAMPLE)((thiscolsum * 4 + 7) >> 4);
    }
    inrow++;
  }
}

static J12SAMPROW *alloc_rows(int n, int len)
{
  J12SAMPROW *r = malloc(sizeof(J12SAMPROW) * n);
  int i;
  for (i = 0; i < n; i++) {
    r[i] = aligned_alloc(64, PAD32(len) * sizeof(J12SAMPLE));
    memset(r[i], 0, PAD32(len) * sizeof(J12SAMPLE));
  }
  return r;
}

/* Time fn(impl, first_row, num_rows) over the whole image (in groups of 8
   rows) and over the first 8 rows repeatedly; returns seconds per pixel. */
typedef void (*convfn)(int impl, int row, int nrows);

static void measure(convfn fn, int impl, int rows, long pixels_per_row,
                    double *whole, double *hot)
{
  double tw[RUNS], th[RUNS], t0;
  int r, y, reps, i;
  reps = (int)(40000000L / (pixels_per_row * 8)) + 1;
  for (r = 0; r < RUNS; r++) {
    t0 = now();
    for (y = 0; y + 8 <= rows; y += 8) fn(impl, y, 8);
    tw[r] = (now() - t0) / ((double)(rows / 8 * 8) * pixels_per_row);
    t0 = now();
    for (i = 0; i < reps; i++) fn(impl, 0, 8);
    th[r] = (now() - t0) / ((double)reps * 8 * pixels_per_row);
  }
  qsort(tw, RUNS, sizeof(double), cmpd);
  qsort(th, RUNS, sizeof(double), cmpd);
  *whole = tw[RUNS / 2];  *hot = th[RUNS / 2];
}

static struct jpeg_compress_struct cc[2];
static struct jpeg_decompress_struct dd[2];
static J12SAMPROW *outrgb;

static void conv_rgbycc(int impl, int row, int nrows)
{
  J12SAMPARRAY ob[3] = { plane[0] + row, plane[1] + row, plane[2] + row };
  (*cc[impl].cconvert->color_convert_12) (&cc[impl], rgb + row, ob, 0,
                                          nrows);
}

static void conv_yccrgb(int impl, int row, int nrows)
{
  (*dd[impl].cconvert->color_convert_12) (&dd[impl], plane, (JDIMENSION)row,
                                          outrgb + row, nrows);
}

static J12SAMPROW *upin, *upout;
static int upw, uph;
static struct jpeg_decompress_struct ud;
static jpeg_component_info ucomp;

static void conv_upsample(int impl, int row, int nrows)
{
  int y;
  for (y = row; y < row + nrows; y++) {
    J12SAMPARRAY out = upout + 2 * y;
    if (impl) jsimd12_h2v2_fancy_upsample(&ud, &ucomp, upin + 1 + y, &out);
    else c_upsample(2, (JDIMENSION)upw, upin + 1 + y, out);
  }
}

int main(int argc, char **argv)
{
  double wS, hS, wC, hC;
  long ppr;
  int rows, y, x;
  convfn fn;

  if (argc < 3) {
    fprintf(stderr, "usage: %s <rgbycc|yccrgb|upsample> image.ppm\n",
            argv[0]);
    return 1;
  }
  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  load_ppm(argv[2]);
  for (x = 0; x < 3; x++) plane[x] = alloc_rows(h, w);
  start_compress(&cc[0], 0);
  start_compress(&cc[1], 1);
  for (y = 0; y + 8 <= h; y += 8) conv_rgbycc(0, y, 8);

  if (!strcmp(argv[1], "rgbycc")) {
    fn = conv_rgbycc;  rows = h;  ppr = w;
  } else if (!strcmp(argv[1], "yccrgb")) {
    outrgb = malloc(sizeof(J12SAMPROW) * h);
    for (y = 0; y < h; y++) outrgb[y] = malloc(sizeof(J12SAMPLE) * w * 3);
    start_decompress(&dd[0], 0);
    start_decompress(&dd[1], 1);
    dd[0].output_width = dd[1].output_width = (JDIMENSION)w;
    fn = conv_yccrgb;  rows = h;  ppr = w;
  } else if (!strcmp(argv[1], "upsample")) {
    upw = w / 2;  uph = h / 2;
    upin = alloc_rows(uph + 2, upw);
    upout = alloc_rows(2 * uph, 2 * upw);
    for (y = 0; y < uph; y++)
      for (x = 0; x < upw; x++) upin[y + 1][x] = plane[1][2 * y][2 * x];
    memcpy(upin[0], upin[1], upw * sizeof(J12SAMPLE));
    memcpy(upin[uph + 1], upin[uph], upw * sizeof(J12SAMPLE));
    ud.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&ud);
    if (!jsimd12_set_h2v2_fancy_upsample(&ud)) return 1;
    ud.max_v_samp_factor = 2;
    ucomp.downsampled_width = (JDIMENSION)upw;
    fn = conv_upsample;  rows = uph;  ppr = 2L * 2 * upw;  /* output */
  } else {
    fprintf(stderr, "unknown mode %s\n", argv[1]);
    return 1;
  }

  measure(fn, 0, rows, ppr, &wC, &hC);
  measure(fn, 1, rows, ppr, &wS, &hS);
  {
    /* Same units as the WITH_PROFILE build of the library:  pixels for color
       conversion, output samples for upsampling. */
    const char *u = fn == conv_upsample ? "Msamples" : "Mpixels";
    printf("%s %s %dx%d | whole image: C %.0f AVX2 %.0f %s/s (%.2fx) | "
           "hot 8-row strip: C %.0f AVX2 %.0f %s/s (%.2fx)\n", argv[1],
           argv[2], w, h, 1e-6 / wC, 1e-6 / wS, u, wC / wS, 1e-6 / hC,
           1e-6 / hS, u, hC / hS);
  }
  return 0;
}
