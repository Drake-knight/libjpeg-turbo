/*
 * idct12_bench.c - microbenchmark: jpeg12_idct_islow() vs. jsimd12_idct_islow()
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * The blocks are real DCT coefficient blocks read from a 12-bit JPEG image,
 * sampled evenly across all components, and the multiplier tables and range
 * limit table are those that the library sets up for that image.  Both
 * implementations are timed over the same pool of blocks, with one clock read
 * per pass over the pool (unlike WITH_PROFILE builds, which read the clock
 * twice per block.)  The SIMD timing includes the library's SIMD wrapper (and
 * thus the C fallback for any declined blocks.)  The output is an 8-row strip
 * of 64 blocks, which is reused.
 *
 * Usage: idct12_bench <12-bit.jpg> [pool_blocks]
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"
#include <stdint.h>
#include <time.h>

EXTERN(void) jsimd12_idct_islow(j_decompress_ptr cinfo,
                                jpeg_component_info *compptr,
                                JCOEFPTR coef_block, J12SAMPARRAY output_buf,
                                JDIMENSION output_col);

#define STRIP  64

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
  struct jpeg_decompress_struct a, d;
  struct jpeg_error_mgr ea, ed;
  FILE *fa, *fd;
  jvirt_barray_ptr *coefs;
  int pool = argc > 2 ? atoi(argv[2]) : 4096, b, ci, r, k, zeros = 0;
  long total = 0, idx;
  JCOEF *blocks;
  unsigned char *compidx;
  J12SAMPLE *outC, *outS;
  J12SAMPROW rowsC[DCTSIZE], rowsS[DCTSIZE];
  double tc[9], ts[9], t0;
  int passes;

  if (argc < 2) {
    fprintf(stderr, "usage: %s 12-bit.jpg [pool_blocks]\n", argv[0]);
    return 1;
  }
  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  fa = fopen(argv[1], "rb");  fd = fopen(argv[1], "rb");
  if (!fa || !fd) return 1;
  a.err = jpeg_std_error(&ea);
  jpeg_create_decompress(&a);
  jpeg_stdio_src(&a, fa);
  jpeg_read_header(&a, TRUE);
  coefs = jpeg_read_coefficients(&a);
  d.err = jpeg_std_error(&ed);
  jpeg_create_decompress(&d);
  jpeg_stdio_src(&d, fd);
  jpeg_read_header(&d, TRUE);
  d.dct_method = JDCT_ISLOW;
  jpeg_start_decompress(&d);
  if (d.data_precision != 12) {
    printf("not a 12-bit JPEG image\n");
    return 1;
  }

  for (ci = 0; ci < a.num_components; ci++)
    total += (long)a.comp_info[ci].width_in_blocks *
             a.comp_info[ci].height_in_blocks;
  blocks = (JCOEF *)malloc((size_t)pool * DCTSIZE2 * sizeof(JCOEF));
  compidx = (unsigned char *)malloc(pool);
  for (b = 0; b < pool; b++) {
    long i = (long)((double)b * total / pool);
    jpeg_component_info *c;
    JBLOCKARRAY row;
    for (ci = 0; i >= (long)a.comp_info[ci].width_in_blocks *
                     a.comp_info[ci].height_in_blocks; ci++)
      i -= (long)a.comp_info[ci].width_in_blocks *
           a.comp_info[ci].height_in_blocks;
    c = a.comp_info + ci;
    row = (*a.mem->access_virt_barray)((j_common_ptr)&a, coefs[ci],
                                       (JDIMENSION)(i / c->width_in_blocks),
                                       1, FALSE);
    memcpy(blocks + (size_t)b * DCTSIZE2, row[0][i % c->width_in_blocks],
           DCTSIZE2 * sizeof(JCOEF));
    compidx[b] = (unsigned char)ci;
    for (k = 1; k < DCTSIZE2; k++) zeros += !blocks[(size_t)b * DCTSIZE2 + k];
  }

  outC = (J12SAMPLE *)malloc(DCTSIZE * STRIP * DCTSIZE * sizeof(J12SAMPLE));
  outS = (J12SAMPLE *)malloc(DCTSIZE * STRIP * DCTSIZE * sizeof(J12SAMPLE));
  for (r = 0; r < DCTSIZE; r++) {
    rowsC[r] = outC + r * STRIP * DCTSIZE;
    rowsS[r] = outS + r * STRIP * DCTSIZE;
  }

  /* correctness cross-check */
  for (b = 0; b < pool; b++) {
    jpeg_component_info *c = d.comp_info + compidx[b];
    JDIMENSION col = (JDIMENSION)((b % STRIP) * DCTSIZE);
    jpeg12_idct_islow(&d, c, blocks + (size_t)b * DCTSIZE2, rowsC, col);
    jsimd12_idct_islow(&d, c, blocks + (size_t)b * DCTSIZE2, rowsS, col);
    if (b % STRIP == STRIP - 1 || b == pool - 1)
      if (memcmp(outC, outS, DCTSIZE * STRIP * DCTSIZE * sizeof(J12SAMPLE))) {
        printf("FAIL: outputs differ\n");
        return 1;
      }
  }

  t0 = now();
  for (b = 0; b < pool; b++)
    jpeg12_idct_islow(&d, d.comp_info + compidx[b],
                      blocks + (size_t)b * DCTSIZE2, rowsC,
                      (JDIMENSION)((b % STRIP) * DCTSIZE));
  passes = (int)(0.25 / (now() - t0 + 1e-9));
  if (passes < 1) passes = 1;

  for (r = 0; r < 9; r++) {
    int p;
    t0 = now();
    for (p = 0; p < passes; p++)
      for (b = 0; b < pool; b++)
        jpeg12_idct_islow(&d, d.comp_info + compidx[b],
                          blocks + (size_t)b * DCTSIZE2, rowsC,
                          (JDIMENSION)((b % STRIP) * DCTSIZE));
    tc[r] = (now() - t0) / ((double)passes * pool);
    t0 = now();
    for (p = 0; p < passes; p++)
      for (b = 0; b < pool; b++)
        jsimd12_idct_islow(&d, d.comp_info + compidx[b],
                           blocks + (size_t)b * DCTSIZE2, rowsS,
                           (JDIMENSION)((b % STRIP) * DCTSIZE));
    ts[r] = (now() - t0) / ((double)passes * pool);
  }
  qsort(tc, 9, sizeof(double), cmp_double);
  qsort(ts, 9, sizeof(double), cmp_double);
  idx = (long)pool * (DCTSIZE2 - 1);
  printf("%s pool=%d zeroAC=%.1f%% | C %.1f ns/blk %.0f Mcoef/s | "
         "AVX2 %.1f ns/blk %.0f Mcoef/s | speedup %.2fx\n",
         strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1], pool,
         100.0 * zeros / idx, tc[4] * 1e9, 64e-6 / tc[4], ts[4] * 1e9,
         64e-6 / ts[4], tc[4] / ts[4]);
  jpeg_abort_decompress(&d);  jpeg_destroy_decompress(&d);
  jpeg_abort_decompress(&a);  jpeg_destroy_decompress(&a);
  fclose(fa);  fclose(fd);
  return 0;
}
