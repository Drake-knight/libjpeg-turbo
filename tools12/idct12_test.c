/*
 * idct12_test.c - bit-exactness test for the 12-bit AVX2 accurate integer IDCT
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * A decompressor is started on a real 12-bit JPEG image, so that the library
 * sets up the real 12-bit range limit table and component structures.  Each
 * test block is then processed by
 *
 *   - jpeg12_idct_islow() (the C implementation),
 *   - jsimd12_idct_islow() (the library's SIMD wrapper, which falls back to
 *     the C implementation for out-of-range blocks), and
 *   - jsimd12_idct_islow_avx2() (the SIMD module itself),
 *
 * with the multiplier table replaced by the table under test.  The test checks
 * that the wrapper's output is identical to the C implementation's output for
 * every block, that the SIMD module accepts a block if and only if every
 * dequantized coefficient d satisfies |d| <= 32767 (and then produces the same
 * output), that it stores nothing when it declines a block, and that no sample
 * outside of the 8x8 output region is modified.
 *
 * Usage: idct12_test <12-bit.jpg> [<8-bit.jpg>] [<12-bit.jpg> ...]
 *   The first file supplies the decompressor state.  An optional 8-bit JPEG
 *   image is used to check that the SIMD dispatcher declines the 8-bit to
 *   12-bit (scaling factor 16) mode.  Additional 12-bit JPEG images supply
 *   real coefficient blocks and quantization tables.
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"
#include <stdint.h>

EXTERN(unsigned int) jsimd12_set_idct_islow(j_decompress_ptr cinfo);
EXTERN(void) jsimd12_idct_islow(j_decompress_ptr cinfo,
                                jpeg_component_info *compptr,
                                JCOEFPTR coef_block, J12SAMPARRAY output_buf,
                                JDIMENSION output_col);
EXTERN(int) jsimd12_idct_islow_avx2(void *dct_table, JCOEFPTR coef_block,
                                    J12SAMPARRAY output_buf,
                                    JDIMENSION output_col);

#define GUARD  16
#define GUARDVAL  ((J12SAMPLE)0x5A5A)
#define MAXCOL  24
#define ROWLEN  (GUARD + MAXCOL + DCTSIZE + GUARD)

static struct jpeg_decompress_struct dinfo;
static jpeg_component_info *comp;
static unsigned long long nblocks, naccepted, ndeclined, nfail;
static const char *phase = "";

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rng(void)
{
  rs ^= rs >> 12;  rs ^= rs << 25;  rs ^= rs >> 27;
  return rs * 2685821657736338717ULL;
}
static long rand_range(long lo, long hi)
{
  return lo + (long)(rng() % (uint64_t)(hi - lo + 1));
}

static void run(const int *qtbl, const JCOEF *coef)
{
  static J12SAMPLE bufC[DCTSIZE][ROWLEN], bufW[DCTSIZE][ROWLEN],
    bufK[DCTSIZE][ROWLEN];
  J12SAMPROW rowsC[DCTSIZE], rowsW[DCTSIZE], rowsK[DCTSIZE];
  JCOEF blk[DCTSIZE2];
  int table[DCTSIZE2], r, c, k, expect, got, bad = 0;
  long maxd = 0;
  JDIMENSION col = (JDIMENSION)(nblocks % (MAXCOL + 1));
  void *saved = comp->dct_table;

  for (k = 0; k < DCTSIZE2; k++) {
    long d = labs((long)coef[k] * qtbl[k]);
    if (d > maxd) maxd = d;
    table[k] = qtbl[k];
  }
  expect = maxd <= 32767;
  for (r = 0; r < DCTSIZE; r++) {
    for (c = 0; c < ROWLEN; c++)
      bufC[r][c] = bufW[r][c] = bufK[r][c] = GUARDVAL;
    rowsC[r] = bufC[r] + GUARD;  rowsW[r] = bufW[r] + GUARD;
    rowsK[r] = bufK[r] + GUARD;
  }
  comp->dct_table = table;
  memcpy(blk, coef, sizeof(blk));
  jpeg12_idct_islow(&dinfo, comp, blk, rowsC, col);
  memcpy(blk, coef, sizeof(blk));
  jsimd12_idct_islow(&dinfo, comp, blk, rowsW, col);
  memcpy(blk, coef, sizeof(blk));
  got = jsimd12_idct_islow_avx2(table, blk, rowsK, col);
  comp->dct_table = saved;
  nblocks++;
  if (got) naccepted++;  else ndeclined++;

  if (memcmp(bufC, bufW, sizeof(bufC))) bad |= 1;
  if (!!got != expect) bad |= 2;
  if (got && memcmp(bufC, bufK, sizeof(bufC))) bad |= 4;
  if (!got)
    for (r = 0; r < DCTSIZE; r++)
      for (c = 0; c < ROWLEN; c++)
        if (bufK[r][c] != GUARDVAL) bad |= 8;
  if (bad) {
    nfail++;
    if (nfail <= 10)
      printf("FAIL (%s): max|d|=%ld accepted=%d:%s%s%s%s\n", phase, maxd, got,
             bad & 1 ? " wrapper-output" : "", bad & 2 ? " accept-decision" : "",
             bad & 4 ? " kernel-output" : "", bad & 8 ? " stored-when-declined" : "");
  }
}

static void start_decompressor(struct jpeg_decompress_struct *d,
                               struct jpeg_error_mgr *e, FILE *f,
                               int precision)
{
  d->err = jpeg_std_error(e);
  jpeg_create_decompress(d);
  jpeg_stdio_src(d, f);
  jpeg_read_header(d, TRUE);
  d->data_precision = precision;
  d->dct_method = JDCT_ISLOW;
  jpeg_start_decompress(d);
}

/* Quantization tables for every quality, as produced by jpeg_set_quality() */
static void quality_tables(int quality, int tbl[2][DCTSIZE2])
{
  struct jpeg_compress_struct cinfo;
  struct jpeg_error_mgr jerr;
  int t, k;
  cinfo.err = jpeg_std_error(&jerr);
  jpeg_create_compress(&cinfo);
  cinfo.data_precision = 12;
  cinfo.in_color_space = JCS_RGB;
  cinfo.input_components = 3;
  jpeg_set_defaults(&cinfo);
  jpeg_set_quality(&cinfo, quality, FALSE);
  for (t = 0; t < 2; t++)
    for (k = 0; k < DCTSIZE2; k++)
      tbl[t][k] = cinfo.quant_tbl_ptrs[t]->quantval[k];
  jpeg_destroy_compress(&cinfo);
}

static void test_synthetic(void)
{
  int tbl[2][DCTSIZE2], q[DCTSIZE2], quality, t, k, r, pat, c, i;
  JCOEF coef[DCTSIZE2];
  static const int fixedq[] = { 1, 2, 3, 255, 256, 4095, 32767, 65535 };

  phase = "library tables, realistic coefficients";
  for (quality = 1; quality <= 100; quality++) {
    quality_tables(quality, tbl);
    for (t = 0; t < 2; t++)
      for (r = 0; r < 200; r++) {
        int dense = r & 1;
        for (k = 0; k < DCTSIZE2; k++) {
          long lim = 16384 / tbl[t][k];
          coef[k] = (JCOEF)((k == 0 || dense || (rng() & 7) == 0) ?
                            rand_range(-lim, lim) : 0);
        }
        run(tbl[t], coef);
      }
  }

  phase = "fixed and random tables, random coefficients";
  for (i = 0; i < (int)(sizeof(fixedq) / sizeof(fixedq[0])) + 4; i++) {
    for (k = 0; k < DCTSIZE2; k++)
      q[k] = i < (int)(sizeof(fixedq) / sizeof(fixedq[0])) ? fixedq[i] :
             (int)rand_range(1, 65535);
    for (r = 0; r < 4000; r++) {
      long lim = (r % 4 == 0) ? 32768 : (r % 4 == 1) ? 32767 / q[0] + 1 :
                 (r % 4 == 2) ? 255 : 4;
      for (k = 0; k < DCTSIZE2; k++) {
        long v = rand_range(-lim, lim);
        coef[k] = (JCOEF)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        if ((rng() & 3) == 0) coef[k] = 0;
      }
      run(q, coef);
    }
  }

  /* Every sign pattern of extreme coefficients in each column (the columns are
     independent in pass 1), at |d| = 32767 (the largest accepted value) and
     |d| = 32768 (the smallest declined value.) */
  phase = "extreme sign patterns at |d| = 32767 and 32768";
  for (i = 0; i < 2; i++) {
    for (k = 0; k < DCTSIZE2; k++) q[k] = 1;
    for (pat = 0; pat < 256; pat++) {
      for (c = 0; c < DCTSIZE; c++)
        for (r = 0; r < DCTSIZE; r++) {
          int bit = (((pat + c * 37) & 255) >> r) & 1;
          coef[r * DCTSIZE + c] = (JCOEF)(bit ? 32767 : -32767);
        }
      if (i) coef[pat % DCTSIZE2] = -32768;
      run(q, coef);
    }
  }

  /* Values straddling the threshold, alone and with other coefficients */
  phase = "threshold";
  for (k = 0; k < DCTSIZE2; k++) q[k] = 3;
  for (i = 0; i < DCTSIZE2; i++)
    for (r = -1; r <= 1; r++) {
      memset(coef, 0, sizeof(coef));
      coef[i] = (JCOEF)((32767 / 3) + r + (r > 0));       /* 32766 .. 32769 */
      if (i & 1) coef[i] = (JCOEF)-coef[i];
      run(q, coef);
    }

  /* DC-only blocks and blocks with AC terms only in some rows/columns (the C
     implementation's shortcuts) */
  phase = "shortcut patterns";
  quality_tables(75, tbl);
  for (r = 0; r < 20000; r++) {
    int rowmask = (int)(rng() & 255), colmask = (int)(rng() & 255);
    memset(coef, 0, sizeof(coef));
    coef[0] = (JCOEF)rand_range(-16384 / tbl[0][0], 16384 / tbl[0][0]);
    if (r & 1)
      for (k = 1; k < DCTSIZE2; k++)
        if (((rowmask >> (k / 8)) & 1) && ((colmask >> (k % 8)) & 1))
          coef[k] = (JCOEF)rand_range(-50, 50);
    run(tbl[0], coef);
  }

  /* Huge coefficients (corrupt data), which must be declined */
  phase = "huge coefficients";
  for (k = 0; k < DCTSIZE2; k++) q[k] = 65535;
  for (r = 0; r < 2000; r++) {
    for (k = 0; k < DCTSIZE2; k++)
      coef[k] = (JCOEF)((rng() & 1) ? -32768 : 32767);
    run(q, coef);
  }
}

static void test_file_blocks(const char *path)
{
  struct jpeg_decompress_struct d;
  struct jpeg_error_mgr e;
  FILE *f = fopen(path, "rb");
  jvirt_barray_ptr *coefs;
  int ci, q[DCTSIZE2], k;
  unsigned long long n0 = nblocks;

  if (!f) { printf("cannot open %s\n", path);  nfail++;  return; }
  d.err = jpeg_std_error(&e);
  jpeg_create_decompress(&d);
  jpeg_stdio_src(&d, f);
  jpeg_read_header(&d, TRUE);
  coefs = jpeg_read_coefficients(&d);
  phase = path;
  for (ci = 0; ci < d.num_components; ci++) {
    jpeg_component_info *c = d.comp_info + ci;
    JDIMENSION row, b;
    for (k = 0; k < DCTSIZE2; k++) q[k] = c->quant_table->quantval[k];
    for (row = 0; row < c->height_in_blocks; row++) {
      JBLOCKARRAY br = (*d.mem->access_virt_barray)((j_common_ptr)&d,
                                                    coefs[ci], row, 1, FALSE);
      for (b = 0; b < c->width_in_blocks; b++)
        run(q, br[0][b]);
    }
  }
  printf("  %s: %llu blocks\n", path, nblocks - n0);
  jpeg_finish_decompress(&d);
  jpeg_destroy_decompress(&d);
  fclose(f);
}

int main(int argc, char **argv)
{
  struct jpeg_error_mgr jerr;
  FILE *f;
  int i;

  if (argc < 2) {
    fprintf(stderr, "usage: %s 12-bit.jpg [8-bit.jpg] [12-bit.jpg ...]\n",
            argv[0]);
    return 1;
  }
  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  if ((f = fopen(argv[1], "rb")) == NULL) return 1;
  start_decompressor(&dinfo, &jerr, f, 12);
  if (dinfo.data_precision != 12) {
    printf("%s is not a 12-bit JPEG image\n", argv[1]);
    return 1;
  }
  comp = dinfo.comp_info;
  printf("dispatcher (12-bit JPEG, 12-bit output): %s\n",
         jsimd12_set_idct_islow(&dinfo) ? "SIMD" : "C");

  test_synthetic();
  for (i = 2; i < argc; i++) {
    FILE *g = fopen(argv[i], "rb");
    struct jpeg_decompress_struct d8;
    struct jpeg_error_mgr e8;
    if (!g) continue;
    d8.err = jpeg_std_error(&e8);
    jpeg_create_decompress(&d8);
    jpeg_stdio_src(&d8, g);
    jpeg_read_header(&d8, TRUE);
    if (d8.data_precision == 8) {
      d8.data_precision = 12;
      d8.dct_method = JDCT_ISLOW;
      jpeg_start_decompress(&d8);
      printf("dispatcher (8-bit JPEG, 12-bit output): %s (must be C)\n",
             jsimd12_set_idct_islow(&d8) ? "SIMD" : "C");
      if (jsimd12_set_idct_islow(&d8)) nfail++;
      jpeg_abort_decompress(&d8);
      jpeg_destroy_decompress(&d8);
      fclose(g);
    } else {
      jpeg_destroy_decompress(&d8);
      fclose(g);
      test_file_blocks(argv[i]);
    }
  }

  printf("%s: %llu blocks (%llu accepted by SIMD, %llu declined), %llu failures\n",
         nfail ? "FAILED" : "PASSED", nblocks, naccepted, ndeclined, nfail);
  jpeg_abort_decompress(&dinfo);
  jpeg_destroy_decompress(&dinfo);
  fclose(f);
  return nfail ? 1 : 0;
}
