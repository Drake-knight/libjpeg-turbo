/*
 * quant12_test.c - bit-exactness test for jsimd12_quantize_avx2()
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Compares the 12-bit AVX2 quantizer with the C quantize() function from
 * jcdctmgr.c.  jcdctmgr.c is compiled into this program for 12-bit data
 * precision (by including it), so the reference is the library's actual C
 * implementation, and the divisor tables are produced by the library's actual
 * start_pass_fdctmgr().
 *
 *   1. Library divisor tables: every quality 1..100 (non-baseline tables),
 *      islow and ifast, luminance and chrominance, with random coefficients of
 *      several magnitudes up to the documented bound and worst-case patterns.
 *   2. Exhaustive quotient boundaries: for every divisor q in [1, 2^20) and
 *      every n, the values t = n * q - 1 and t = n * q (t = |x| + (q >> 1)),
 *      for both signs of x and |x| < 2^22 (the domain of the exactness proof
 *      in jquanti12-avx2.asm.)  Since floating point division by a fixed q
 *      and truncation are both monotonic, correct results at every boundary
 *      imply correct results for every t in the domain.  This is repeated in
 *      all four IEEE rounding modes and with FTZ/DAZ enabled.
 *   3. Every block is checked with rotating (unaligned) buffer offsets, guard
 *      words around the output, and a check that the workspace is not
 *      modified.
 *
 * Usage: quant12_test [quick]
 *   quick = test every 97th divisor in step 2 and only the default rounding
 *           mode (for slow environments, e.g. emulation)
 */

#define BITS_IN_JSAMPLE  12
#include "jcdctmgr.c"

#include <fenv.h>
#include <stdint.h>
#include <xmmintrin.h>

EXTERN(void) jsimd12_quantize_avx2(JCOEFPTR coef_block, DCTELEM *divisors,
                                   DCTELEM *workspace);
extern const int jconst_quantize12_avx2[];

#define XMAX  ((1L << 22) - 1)         /* |x| < 2^22 (proof domain) */
#define QMAX  ((1L << 20) - 1)         /* q < 2^20 */
#define GUARD  16
#define GUARDVAL  ((JCOEF)0x5A5A)

static unsigned long long nblocks, ncoefs, nfail;
static JCOEF outbuf[GUARD + DCTSIZE2 + 8 + GUARD];
static DCTELEM wsbuf[DCTSIZE2 + 8], divbuf[DCTSIZE2 + 8];
static const char *phase = "";


static void check_block(const DCTELEM *divisors, const DCTELEM *x)
{
  JCOEF ref[DCTSIZE2];
  DCTELEM wscopy[DCTSIZE2], divcopy[DCTSIZE2];
  int i, off = (int)(nblocks & 7), bad = 0;
  JCOEF *out = outbuf + GUARD + off;
  DCTELEM *ws = wsbuf + (7 - off), *dv = divbuf + off;

  memcpy(ws, x, sizeof(DCTELEM) * DCTSIZE2);
  memcpy(dv, divisors, sizeof(DCTELEM) * DCTSIZE2);
  memcpy(wscopy, x, sizeof(DCTELEM) * DCTSIZE2);
  memcpy(divcopy, divisors, sizeof(DCTELEM) * DCTSIZE2);
  for (i = 0; i < (int)(sizeof(outbuf) / sizeof(JCOEF)); i++)
    outbuf[i] = GUARDVAL;

  quantize(ref, divcopy, wscopy);
  jsimd12_quantize_avx2(out, dv, ws);
  nblocks++;  ncoefs += DCTSIZE2;

  if (memcmp(ref, out, sizeof(ref)))
    bad = 1;
  if (memcmp(ws, x, sizeof(DCTELEM) * DCTSIZE2) ||
      memcmp(dv, divisors, sizeof(DCTELEM) * DCTSIZE2))
    bad = 2;
  for (i = 0; i < (int)(sizeof(outbuf) / sizeof(JCOEF)); i++)
    if ((i < GUARD + off || i >= GUARD + off + DCTSIZE2) &&
        outbuf[i] != GUARDVAL)
      bad = 3;
  if (bad) {
    nfail++;
    if (nfail <= 10) {
      printf("FAIL (%s, %s):", phase, bad == 1 ? "mismatch" :
             bad == 2 ? "input modified" : "guard overwritten");
      for (i = 0; i < DCTSIZE2; i++)
        if (ref[i] != out[i]) {
          printf(" i=%d x=%ld q=%ld C=%d SIMD=%d", i, (long)x[i],
                 (long)divisors[i], ref[i], out[i]);
          break;
        }
      printf("\n");
    }
  }
}


/* xorshift64* */
static uint64_t rng_state = 0x9E3779B97F4A7C15ULL;
static uint64_t rng(void)
{
  rng_state ^= rng_state >> 12;  rng_state ^= rng_state << 25;
  rng_state ^= rng_state >> 27;
  return rng_state * 2685821657736338717ULL;
}
static long rand_range(long lo, long hi)    /* inclusive */
{
  return lo + (long)(rng() % (uint64_t)(hi - lo + 1));
}


/* Use the library's own start_pass_fdctmgr() to compute the divisor tables
   for the given quality and DCT method. */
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
  jpeg_set_quality(&cinfo, quality, FALSE);
  cinfo.dct_method = method;
  _jinit_forward_dct(&cinfo);
  cinfo.fdct->start_pass(&cinfo);
  fdct = (my_fdct_ptr)cinfo.fdct;
  memcpy(divisors[0], fdct->divisors[0], sizeof(DCTELEM) * DCTSIZE2);
  memcpy(divisors[1], fdct->divisors[1], sizeof(DCTELEM) * DCTSIZE2);
  jpeg_destroy_compress(&cinfo);
}


static void test_library_tables(void)
{
  static const long mags[] = { 16, 256, 4096, 65536, 2228224, 3519796, XMAX };
  DCTELEM divisors[2][DCTSIZE2], x[DCTSIZE2];
  int quality, m, t, i, r, k;
  long qmin = QMAX, qmax = 0;

  for (m = 0; m < 2; m++) {
    J_DCT_METHOD method = m ? JDCT_IFAST : JDCT_ISLOW;
    phase = m ? "library tables, ifast" : "library tables, islow";
    for (quality = 1; quality <= 100; quality++) {
      get_divisors(quality, method, divisors);
      for (t = 0; t < 2; t++) {
        for (i = 0; i < DCTSIZE2; i++) {
          if (divisors[t][i] < qmin) qmin = divisors[t][i];
          if (divisors[t][i] > qmax) qmax = divisors[t][i];
        }
        /* random coefficients of each magnitude class */
        for (k = 0; k < (int)(sizeof(mags) / sizeof(mags[0])); k++)
          for (r = 0; r < 64; r++) {
            for (i = 0; i < DCTSIZE2; i++)
              x[i] = rand_range(-mags[k], mags[k]);
            check_block(divisors[t], x);
          }
        /* worst-case patterns */
        for (k = 0; k < 6; k++) {
          for (i = 0; i < DCTSIZE2; i++) {
            long q = divisors[t][i];
            switch (k) {
            case 0:  x[i] = XMAX;  break;
            case 1:  x[i] = -XMAX;  break;
            case 2:  x[i] = (i & 1) ? XMAX : -XMAX;  break;
            case 3:  x[i] = 0;  break;
            /* exactly at and just below a rounding boundary */
            case 4:  x[i] = (i & 1 ? -1 : 1) * (q * (i + 1) - (q >> 1));  break;
            default: x[i] = (i & 1 ? -1 : 1) * (q * (i + 1) - (q >> 1) - 1);
            }
          }
          check_block(divisors[t], x);
        }
      }
    }
  }
  printf("  library divisor tables: q range [%ld, %ld]\n", qmin, qmax);
}


/* Every quotient boundary for every divisor in [1, 2^20) (or every step-th
   divisor in quick mode) */
static void test_boundaries(long step)
{
  DCTELEM divisors[DCTSIZE2], x[DCTSIZE2];
  long q, n, t, tmax;
  int i, cnt = 0, s;

  for (q = 1; q <= QMAX; q += (q < 4096 ? 1 : step)) {
    for (i = 0; i < DCTSIZE2; i++) divisors[i] = q;
    tmax = XMAX + (q >> 1);
    for (n = 1; n * q <= tmax; n++) {
      for (t = n * q - 1; t <= n * q; t++) {
        long ax = t - (q >> 1);
        if (ax < 0 || ax > XMAX) continue;
        for (s = 0; s < 2; s++) {
          x[cnt++] = s ? -ax : ax;
          if (cnt == DCTSIZE2) { check_block(divisors, x);  cnt = 0; }
        }
      }
    }
    /* flush (pad with zeros, which are also valid) */
    if (cnt) {
      while (cnt < DCTSIZE2) x[cnt++] = 0;
      check_block(divisors, x);  cnt = 0;
    }
  }
}


int main(int argc, char **argv)
{
  int quick = (argc > 1 && !strcmp(argv[1], "quick"));
  static const struct { int mode;  const char *name; } modes[] = {
    { FE_TONEAREST, "round to nearest" }, { FE_UPWARD, "round up" },
    { FE_DOWNWARD, "round down" }, { FE_TOWARDZERO, "round toward zero" }
  };
  unsigned int csr = _mm_getcsr();
  int m;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  printf("sizeof(DCTELEM) = %d, jconst_quantize12_avx2[0] = %d\n",
         (int)sizeof(DCTELEM), jconst_quantize12_avx2[0]);
  if (jconst_quantize12_avx2[0] != (int)sizeof(DCTELEM)) {
    printf("FAIL: DCTELEM size mismatch\n");
    return 1;
  }

  test_library_tables();
  printf("  after library tables: %llu blocks, %llu failures\n", nblocks,
         nfail);

  for (m = 0; m < (quick ? 1 : 4); m++) {
    unsigned long long b0 = nblocks;
    fesetround(modes[m].mode);
    phase = modes[m].name;
    test_boundaries(quick ? 97 : 1);
    fesetround(FE_TONEAREST);
    printf("  boundaries, %s: %llu blocks (%llu coefficients)\n",
           modes[m].name, nblocks - b0, (nblocks - b0) * DCTSIZE2);
  }
  if (!quick) {
    unsigned long long b0 = nblocks;
    _mm_setcsr(csr | 0x8040);           /* FTZ | DAZ */
    phase = "FTZ/DAZ";
    test_boundaries(1);
    _mm_setcsr(csr);
    printf("  boundaries, FTZ/DAZ: %llu blocks\n", nblocks - b0);
  }

  printf("%s: %llu blocks, %llu coefficients, %llu failures\n",
         nfail ? "FAILED" : "PASSED", nblocks, ncoefs, nfail);
  return nfail ? 1 : 0;
}
