/*
 * fdct12_bench.c - microbenchmark of the 12-bit accurate integer forward DCT
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Times jpeg12_fdct_islow() (C) and jsimd12_fdct_islow_avx2() on a pool of
 * real 8x8 sample blocks (12-bit samples minus 2048) from the R, G, and B
 * planes of a PPM image.  The DCT is performed in place, so each block is
 * first copied into the workspace; the time for the copy alone is measured
 * separately and subtracted.  Each figure is the median of 9 runs.  The
 * workspace is 32-byte-aligned, as in the library (whose memory manager
 * aligns to 32 bytes in SIMD builds); for information, the measurement is
 * repeated with a workspace that is only 16-byte-aligned.
 *
 *   fdct12_bench <image.ppm> [pool_blocks]
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"
#include <time.h>

EXTERN(int) jsimd12_fdct_islow_avx2(DCTELEM *data);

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

#define RUNS  9

static DCTELEM wsbuf[DCTSIZE2 * 2] __attribute__((aligned(64)));
static long sink;

/* Stores the median copy, C, and AVX2 times per block (seconds) in res. */
static void measure(DCTELEM (*blk)[DCTSIZE2], int pool, int passes,
                    DCTELEM *ws, double res[3])
{
  double tcopy[RUNS], tc[RUNS], ts[RUNS], t0;
  int r, p, b;

  for (r = 0; r < RUNS; r++) {
    t0 = now();
    for (p = 0; p < passes; p++)
      for (b = 0; b < pool; b++) {
        memcpy(ws, blk[b], sizeof(DCTELEM) * DCTSIZE2);
        __asm__ volatile("" : : "r"(ws) : "memory");
        sink += ws[b & 63];
      }
    tcopy[r] = (now() - t0) / ((double)passes * pool);
    t0 = now();
    for (p = 0; p < passes; p++)
      for (b = 0; b < pool; b++) {
        memcpy(ws, blk[b], sizeof(DCTELEM) * DCTSIZE2);
        jpeg12_fdct_islow(ws);
        sink += ws[b & 63];
      }
    tc[r] = (now() - t0) / ((double)passes * pool);
    t0 = now();
    for (p = 0; p < passes; p++)
      for (b = 0; b < pool; b++) {
        memcpy(ws, blk[b], sizeof(DCTELEM) * DCTSIZE2);
        if (!jsimd12_fdct_islow_avx2(ws)) jpeg12_fdct_islow(ws);
        sink += ws[b & 63];
      }
    ts[r] = (now() - t0) / ((double)passes * pool);
  }
  qsort(tcopy, RUNS, sizeof(double), cmpd);
  qsort(tc, RUNS, sizeof(double), cmpd);
  qsort(ts, RUNS, sizeof(double), cmpd);
  res[0] = tcopy[RUNS / 2];  res[1] = tc[RUNS / 2];  res[2] = ts[RUNS / 2];
}

int main(int argc, char **argv)
{
  FILE *f;
  int w, h, maxval, bytes, pool = 4096, b, a, passes;
  unsigned char *pix;
  DCTELEM (*blk)[DCTSIZE2];
  double res[3];
  long nblk;

  if (argc < 2) {
    fprintf(stderr, "usage: %s image.ppm [pool_blocks]\n", argv[0]);
    return 1;
  }
  if (argc > 2) pool = atoi(argv[2]);
  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  if ((f = fopen(argv[1], "rb")) == NULL ||
      fscanf(f, "P6 %d %d %d", &w, &h, &maxval) != 3 || fgetc(f) < 0) {
    fprintf(stderr, "%s: not a binary PPM image\n", argv[1]);
    return 1;
  }
  bytes = maxval > 255 ? 2 : 1;
  pix = (unsigned char *)malloc((size_t)w * h * 3 * bytes);
  blk = malloc(sizeof(*blk) * pool);
  if (!pix || !blk || fread(pix, (size_t)w * h * 3 * bytes, 1, f) != 1) {
    fprintf(stderr, "%s: truncated\n", argv[1]);
    return 1;
  }
  fclose(f);

  /* Pick blocks evenly spaced across the image (all three planes.) */
  nblk = (long)(w / DCTSIZE) * (h / DCTSIZE) * 3;
  for (b = 0; b < pool; b++) {
    long n = (long)((double)b * nblk / pool), c = n % 3, bi = n / 3;
    int bx = (int)(bi % (w / DCTSIZE)) * DCTSIZE;
    int by = (int)(bi / (w / DCTSIZE)) * DCTSIZE, x, y;
    for (y = 0; y < DCTSIZE; y++)
      for (x = 0; x < DCTSIZE; x++) {
        size_t o = (((size_t)(by + y) * w) + bx + x) * 3 + c;
        long s = bytes == 2 ? (pix[o * 2] << 8) | pix[o * 2 + 1] : pix[o];
        blk[b][y * DCTSIZE + x] = (DCTELEM)(s * 4095 / maxval - 2048);
      }
  }
  passes = (int)(400000000L / ((long)pool * 64));
  if (passes < 1) passes = 1;

  for (a = 0; a < 2; a++) {
    measure(blk, pool, passes, a ? wsbuf + 16 / sizeof(DCTELEM) : wsbuf, res);
    printf("%s pool=%d sizeof(DCTELEM)=%d workspace %s | copy %.1f ns | "
           "C %.1f ns/blk %.0f Mcoef/s | AVX2 %.1f ns/blk %.0f Mcoef/s | "
           "speedup %.2fx%s\n", argv[1], pool, (int)sizeof(DCTELEM),
           a ? "16-byte-aligned only" : "32-byte-aligned", res[0] * 1e9,
           (res[1] - res[0]) * 1e9, 64e-6 / (res[1] - res[0]),
           (res[2] - res[0]) * 1e9, 64e-6 / (res[2] - res[0]),
           (res[1] - res[0]) / (res[2] - res[0]), sink == 1 ? " " : "");
  }
  free(blk);  free(pix);
  return 0;
}
