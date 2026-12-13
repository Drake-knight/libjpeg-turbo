/*
 * fdct12_test.c - bit-exactness test for the 12-bit AVX2 accurate integer
 *                 forward DCT
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Each block is processed by
 *   - jpeg12_fdct_islow() (the C implementation),
 *   - the method returned by jsimd12_set_fdct_islow() (the library's SIMD
 *     wrapper, which falls back to C for out-of-range blocks), and
 *   - jsimd12_fdct_islow_avx2() (the SIMD module itself).
 * The wrapper must match C for every block.  The module must accept a block
 * if and only if every |input| <= 2216, must then match C, must store nothing
 * when it declines a block, and must not modify the elements around the
 * block.  Inputs are always in [-34816, 30719] (a 16-bit sample minus
 * CENTERJ12SAMPLE), which is the range that convsamp() produces.
 *
 *   fdct12_test [image.ppm ...]
 *
 * PPM images (8-bit or 16-bit) supply real sample blocks, both scaled to 12
 * bits and (for 16-bit images) unscaled, i.e. not range-limited.
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"
#include <math.h>
#include <stdint.h>

EXTERN(unsigned int) jsimd12_set_fdct_islow(j_compress_ptr cinfo,
                                            forward_DCT_method_ptr *method);
EXTERN(int) jsimd12_fdct_islow_avx2(DCTELEM *data);

#define LO  (-32768L - 2048L)
#define HI  (32767L - 2048L)
#define THRESHOLD  2216
#define GUARD  8
#define GUARDVAL  ((DCTELEM)0x5A5A5A5A)

static forward_DCT_method_ptr wrapper;
static unsigned long long nblocks, naccepted, ndeclined, nfail, nwrong;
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

static void run(const long *in)
{
  DCTELEM c[DCTSIZE2], w[DCTSIZE2], buf[GUARD + DCTSIZE2 + GUARD + 1], *k;
  long maxabs = 0;
  int i, got, expect, bad = 0;

  /* Alternate between aligned and misaligned (by one element) blocks. */
  k = buf + GUARD + (nblocks & 1);
  for (i = 0; i < GUARD + DCTSIZE2 + GUARD + 1; i++) buf[i] = GUARDVAL;
  for (i = 0; i < DCTSIZE2; i++) {
    c[i] = w[i] = k[i] = (DCTELEM)in[i];
    if (labs(in[i]) > maxabs) maxabs = labs(in[i]);
  }
  jpeg12_fdct_islow(c);
  (*wrapper) (w);
  got = jsimd12_fdct_islow_avx2(k);
  expect = maxabs <= THRESHOLD;

  if (memcmp(c, w, sizeof(c))) bad |= 1;
  if (got != expect) bad |= 2;
  for (i = 0; i < DCTSIZE2; i++)
    if (k[i] != (got ? c[i] : (DCTELEM)in[i])) bad |= 4;
  if (got && (bad & 4)) nwrong++;
  for (i = 0; i < GUARD + (int)(nblocks & 1); i++)
    if (buf[i] != GUARDVAL) bad |= 8;
  for (i = (int)(k - buf) + DCTSIZE2; i < GUARD + DCTSIZE2 + GUARD + 1; i++)
    if (buf[i] != GUARDVAL) bad |= 8;

  nblocks++;
  if (got) naccepted++; else ndeclined++;
  if (bad) {
    if (nfail < 10) {
      printf("FAIL [%s] block %llu, max |x| = %ld:%s%s%s%s\n", phase, nblocks,
             maxabs, bad & 1 ? " wrapper != C" : "",
             bad & 2 ? " wrong accept/decline" : "",
             bad & 4 ? " output != C (or modified when declined)" : "",
             bad & 8 ? " guard modified" : "");
    }
    nfail++;
  }
}

static double basis(int u, int x)
{
  return cos((2 * x + 1) * u * M_PI / 16);
}

static long clampin(long v)
{
  return v < LO ? LO : (v > HI ? HI : v);
}

static void test_synthetic(void)
{
  static const long mags[] = { 1, 2047, 2048, 2215, 2216, 2217, 2218, 4096,
                               30719, 34816 };
  long in[DCTSIZE2];
  int i, n, u, v, s, m, pos;

  phase = "constant";
  for (n = -2048; n <= 2047; n++) {
    for (i = 0; i < DCTSIZE2; i++) in[i] = n;
    run(in);
  }
  for (n = 0; n < 2; n++) {
    for (i = 0; i < DCTSIZE2; i++) in[i] = n ? HI : LO;
    run(in);
  }

  /* Blocks whose signs match (or oppose) the weights of output (v,u), which
     maximize the magnitude of that output and of the pass-2 intermediate
     values.  The overflow bound for T = 2217 is attained by v = 2 or 6,
     u = 0. */
  phase = "basis sign patterns";
  for (v = 0; v < DCTSIZE; v++)
    for (u = 0; u < DCTSIZE; u++)
      for (m = 0; m < (int)(sizeof(mags) / sizeof(mags[0])); m++)
        for (s = 0; s < 2; s++) {
          for (i = 0; i < DCTSIZE2; i++) {
            int pos_sign = (basis(v, i / 8) * basis(u, i % 8) > 0) ^ s;
            in[i] = clampin(pos_sign ? mags[m] : -mags[m]);
          }
          run(in);
        }

  /* One element at the threshold in each position */
  phase = "threshold";
  for (pos = 0; pos < DCTSIZE2; pos++)
    for (m = 0; m < 4; m++) {
      static const long t[4] = { THRESHOLD, -THRESHOLD, THRESHOLD + 1,
                                 -THRESHOLD - 1 };
      for (i = 0; i < DCTSIZE2; i++) in[i] = rand_range(-2048, 2047);
      in[pos] = t[m];
      run(in);
    }

  phase = "random 12-bit";
  for (n = 0; n < 300000; n++) {
    for (i = 0; i < DCTSIZE2; i++) in[i] = rand_range(-2048, 2047);
    run(in);
  }
  phase = "random +/-2216";
  for (n = 0; n < 200000; n++) {
    for (i = 0; i < DCTSIZE2; i++) in[i] = rand_range(-THRESHOLD, THRESHOLD);
    run(in);
  }
  phase = "random two-valued +/-2216";
  for (n = 0; n < 200000; n++) {
    for (i = 0; i < DCTSIZE2; i++)
      in[i] = (rng() & 1) ? THRESHOLD : -THRESHOLD;
    run(in);
  }
  phase = "random full range";
  for (n = 0; n < 100000; n++) {
    for (i = 0; i < DCTSIZE2; i++) in[i] = rand_range(LO, HI);
    run(in);
  }
  phase = "random two-valued full range";
  for (n = 0; n < 100000; n++) {
    for (i = 0; i < DCTSIZE2; i++) in[i] = (rng() & 1) ? HI : LO;
    run(in);
  }
}

static void test_ppm(const char *path)
{
  FILE *f = fopen(path, "rb");
  int w, h, maxval, bytes, bx, by, c, x, y, scaled;
  unsigned char *pix;
  long in[DCTSIZE2];
  unsigned long long before = nblocks;

  if (!f || fscanf(f, "P6 %d %d %d", &w, &h, &maxval) != 3 || fgetc(f) < 0) {
    printf("%s: not a binary PPM image\n", path);
    nfail++;
    if (f) fclose(f);
    return;
  }
  bytes = maxval > 255 ? 2 : 1;
  pix = (unsigned char *)malloc((size_t)w * h * 3 * bytes);
  if (!pix || fread(pix, (size_t)w * h * 3 * bytes, 1, f) != 1) {
    printf("%s: truncated\n", path);
    nfail++;
    free(pix);  fclose(f);
    return;
  }
  fclose(f);
  for (scaled = 1; scaled >= (bytes == 2 ? 0 : 1); scaled--) {
    phase = scaled ? "image (12-bit samples)" : "image (unscaled 16-bit)";
    for (by = 0; by + DCTSIZE <= h; by += DCTSIZE)
      for (bx = 0; bx + DCTSIZE <= w; bx += DCTSIZE)
        for (c = 0; c < 3; c++) {
          for (y = 0; y < DCTSIZE; y++)
            for (x = 0; x < DCTSIZE; x++) {
              size_t o = (((size_t)(by + y) * w) + bx + x) * 3 + c;
              long s = bytes == 2 ? (pix[o * 2] << 8) | pix[o * 2 + 1] :
                       pix[o];
              if (scaled) s = s * 4095 / maxval;
              in[y * DCTSIZE + x] = s - 2048;
            }
          run(in);
        }
  }
  free(pix);
  printf("  %s: %llu blocks\n", path, nblocks - before);
}

int main(int argc, char **argv)
{
  struct jpeg_compress_struct cinfo;
  struct jpeg_error_mgr jerr;
  int i;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  cinfo.err = jpeg_std_error(&jerr);
  jpeg_create_compress(&cinfo);
  if (!jsimd12_set_fdct_islow(&cinfo, &wrapper)) {
    printf("FAILED: the SIMD dispatcher did not select the SIMD "
           "implementation\n");
    return 1;
  }
  printf("dispatcher: SIMD (sizeof(DCTELEM) = %d)\n", (int)sizeof(DCTELEM));

  test_synthetic();
  for (i = 1; i < argc; i++) test_ppm(argv[i]);

  printf("%s: %llu blocks (%llu accepted by SIMD, %llu declined), %llu "
         "failures\n", nfail ? "FAILED" : "PASSED", nblocks, naccepted,
         ndeclined, nfail);
  if (nwrong)
    printf("  (%llu blocks accepted by SIMD produced output different from "
           "C)\n", nwrong);
  jpeg_destroy_compress(&cinfo);
  return nfail ? 1 : 0;
}
