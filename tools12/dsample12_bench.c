/*
 * dsample12_bench.c - microbenchmark: C h2v2_downsample() vs.
 *                     jsimd12_h2v2_downsample_avx2()
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * The input is the full-resolution Cb plane of a real image (a binary PPM with
 * any maxval, rescaled to 12 bits and converted to YCbCr.)  Each call
 * downsamples one 2-row group to one output row, as libjpeg does for 4:2:0
 * chroma.  Throughput is reported in input samples/s, the unit used by the
 * "Downsampling" line of WITH_PROFILE builds.  Only the chroma downsampling
 * itself is timed (WITH_PROFILE builds also include the luminance component,
 * which is copied rather than downsampled.)
 *
 * Usage: dsample12_bench <image.ppm>
 */

#define BITS_IN_JSAMPLE  12
#include "jcsample.c"

#include <stdint.h>
#include <time.h>

EXTERN(void) jsimd12_h2v2_downsample_avx2
  (JDIMENSION image_width, int max_v_samp_factor, JDIMENSION v_samp_factor,
   JDIMENSION width_in_blocks, J12SAMPARRAY input_data,
   J12SAMPARRAY output_data);

static double now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int cmp_double(const void *a, const void *b)
{
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

int main(int argc, char **argv)
{
  struct jpeg_compress_struct cinfo;
  struct jpeg_error_mgr jerr;
  jpeg_component_info comp;
  FILE *f;
  int w, h, maxval, n, x, y, r, rows;
  JDIMENSION wblocks, padw;
  unsigned char *raw;
  J12SAMPLE *plane, *outC, *outS;
  J12SAMPROW *inrows, outrowC, outrowS;
  double tc[9], ts[9], t0, sc, ss, hc, hs;
  int pass, npass;

  if (argc < 2) {
    fprintf(stderr, "usage: %s image.ppm\n", argv[0]);
    return 1;
  }
  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  if ((f = fopen(argv[1], "rb")) == NULL ||
      fscanf(f, "P6 %d %d %d", &w, &h, &maxval) != 3 || fgetc(f) < 0) {
    fprintf(stderr, "cannot read %s\n", argv[1]);
    return 1;
  }
  n = maxval > 255 ? 2 : 1;
  wblocks = ((JDIMENSION)(w + 1) / 2 + DCTSIZE - 1) / DCTSIZE;
  padw = wblocks * DCTSIZE * 2;
  rows = h & ~1;
  raw = (unsigned char *)malloc((size_t)w * 3 * n);
  plane = (J12SAMPLE *)malloc((size_t)padw * rows * sizeof(J12SAMPLE));
  inrows = (J12SAMPROW *)malloc(rows * sizeof(J12SAMPROW));
  outC = (J12SAMPLE *)malloc(padw / 2 * sizeof(J12SAMPLE));
  outS = (J12SAMPLE *)malloc(padw / 2 * sizeof(J12SAMPLE));
  for (y = 0; y < rows; y++) {
    if (fread(raw, n, (size_t)w * 3, f) != (size_t)w * 3) {
      fprintf(stderr, "short read\n");  return 1;
    }
    inrows[y] = plane + (size_t)y * padw;
    for (x = 0; x < w; x++) {
      long c[3];
      int k;
      for (k = 0; k < 3; k++) {
        long v = n == 2 ? (raw[(x * 3 + k) * 2] << 8) | raw[(x * 3 + k) * 2 + 1] :
                 raw[x * 3 + k];
        c[k] = (v * 4095 + maxval / 2) / maxval;
      }
      inrows[y][x] = (J12SAMPLE)(-0.16874 * c[0] - 0.33126 * c[1] +
                                 0.5 * c[2] + 2048.5);
    }
  }
  fclose(f);

  cinfo.err = jpeg_std_error(&jerr);
  jpeg_create_compress(&cinfo);
  cinfo.data_precision = 12;
  cinfo.in_color_space = JCS_YCbCr;
  cinfo.input_components = 3;
  jpeg_set_defaults(&cinfo);
  cinfo.image_width = w;
  cinfo.max_v_samp_factor = 2;
  memset(&comp, 0, sizeof(comp));
  comp.v_samp_factor = 1;
  comp.width_in_blocks = wblocks;
  outrowC = outC;  outrowS = outS;

  /* correctness cross-check over the whole plane */
  for (y = 0; y < rows; y += 2) {
    h2v2_downsample(&cinfo, &comp, inrows + y, &outrowC);
    jsimd12_h2v2_downsample_avx2(w, 2, 1, wblocks, inrows + y, &outrowS);
    if (memcmp(outC, outS, padw / 2 * sizeof(J12SAMPLE))) {
      printf("FAIL: outputs differ at row %d\n", y);
      return 1;
    }
  }

  for (r = 0; r < 9; r++) {
    t0 = now();
    for (y = 0; y < rows; y += 2)
      h2v2_downsample(&cinfo, &comp, inrows + y, &outrowC);
    tc[r] = now() - t0;
    t0 = now();
    for (y = 0; y < rows; y += 2)
      jsimd12_h2v2_downsample_avx2(w, 2, 1, wblocks, inrows + y, &outrowS);
    ts[r] = now() - t0;
  }
  qsort(tc, 9, sizeof(double), cmp_double);
  qsort(ts, 9, sizeof(double), cmp_double);
  sc = (double)w * rows / tc[4] / 1e6;
  ss = (double)w * rows / ts[4] / 1e6;
  /* hot:  the first 8 rows (4 row groups), repeated, approximating rows that
     the color converter has just written into the preprocessing buffer */
  npass = rows / 8;
  for (r = 0; r < 9; r++) {
    t0 = now();
    for (pass = 0; pass < npass; pass++)
      for (y = 0; y < 8; y += 2)
        h2v2_downsample(&cinfo, &comp, inrows + y, &outrowC);
    tc[r] = now() - t0;
    t0 = now();
    for (pass = 0; pass < npass; pass++)
      for (y = 0; y < 8; y += 2)
        jsimd12_h2v2_downsample_avx2(w, 2, 1, wblocks, inrows + y, &outrowS);
    ts[r] = now() - t0;
  }
  qsort(tc, 9, sizeof(double), cmp_double);
  qsort(ts, 9, sizeof(double), cmp_double);
  hc = (double)w * 8 * npass / tc[4] / 1e6;
  hs = (double)w * 8 * npass / ts[4] / 1e6;
  printf("%s %dx%d | whole plane: C %.0f AVX2 %.0f Msamples/s (%.2fx) | "
         "hot 8-row strip: C %.0f AVX2 %.0f Msamples/s (%.2fx)\n",
         strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1], w, h,
         sc, ss, ss / sc, hc, hs, hs / hc);
  jpeg_destroy_compress(&cinfo);
  return 0;
}
