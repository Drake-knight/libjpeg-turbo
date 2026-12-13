/*
 * upsample12_test.c - bit-exactness test for the 12-bit AVX2 h2v2 fancy
 *                     upsampler
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * The library's SIMD wrapper (jsimd12_h2v2_fancy_upsample()) is compared
 * with a copy of the 12-bit instance of h2v2_fancy_upsample() from jdsample.c
 * (which is static.)  The test fails if
 *   - any output sample in the first 2 * width samples of an output row
 *     differs,
 *   - any input row is modified,
 *   - the SIMD implementation reads any input sample beyond the end of the
 *     row rounded up to a multiple of 16 samples (each input row ends there,
 *     at a page boundary followed by an inaccessible page), or
 *   - it writes any output sample beyond 2 * (width rounded up to a multiple
 *     of 16) samples (each output row ends there, at a page boundary followed
 *     by an inaccessible page.)
 * An inaccessible page is hit as a crash.  The library pads all of these rows
 * to a multiple of 32 samples, so the test is stricter than necessary.
 * Inputs are in [0, 4095] (the range that the inverse DCT produces) and
 * include all-4095 blocks (the largest intermediate values), extreme values,
 * constant rows, and random data, for widths 3-200 and several larger widths,
 * with max_v_samp_factor 2 and 4, and with the context rows aliased as at the
 * top and bottom of an image.
 *
 *   upsample12_test
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

EXTERN(unsigned int) jsimd12_set_h2v2_fancy_upsample(j_decompress_ptr cinfo);
EXTERN(void) jsimd12_h2v2_fancy_upsample(j_decompress_ptr cinfo,
                                         jpeg_component_info *compptr,
                                         J12SAMPARRAY input_data,
                                         J12SAMPARRAY *output_data_ptr);

#define MAXWIDTH  8200
#define MAXW16  ((MAXWIDTH + 15) & ~15)
#define MAXV  4
#define NIN  (MAXV / 2 + 2)             /* input rows incl. context rows */

static unsigned long long nrows, nfail;
static const char *phase = "";

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rng(void)
{
  rs ^= rs >> 12;  rs ^= rs << 25;  rs ^= rs >> 27;
  return rs * 2685821657736338717ULL;
}

/* Copy of h2v2_fancy_upsample() from jdsample.c (12-bit instance) */
static void ref_upsample(int max_v_samp_factor, JDIMENSION downsampled_width,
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
      if (v == 0)
        inptr1 = input_data[inrow - 1];
      else
        inptr1 = input_data[inrow + 1];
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

/* Allocate a buffer of the given size that ends at a page boundary followed
   by an inaccessible page. */
static void *alloc_guarded(size_t size)
{
  size_t page, total;
  unsigned char *p;
#ifdef _WIN32
  SYSTEM_INFO si;
  DWORD old;
  GetSystemInfo(&si);
  page = si.dwPageSize;
  total = (size + page - 1) / page * page + page;
  p = VirtualAlloc(NULL, total, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!p || !VirtualProtect(p + total - page, page, PAGE_NOACCESS, &old))
    exit(2);
#else
  page = (size_t)sysconf(_SC_PAGESIZE);
  total = (size + page - 1) / page * page + page;
  p = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1,
           0);
  if (p == MAP_FAILED || mprotect(p + total - page, page, PROT_NONE))
    exit(2);
#endif
  return p + total - page - size;
}

static struct jpeg_decompress_struct dinfo;
static struct jpeg_error_mgr jerr;
static J12SAMPLE *inbase[NIN], *outbase[MAXV], *outref[MAXV];
static J12SAMPLE incopy[NIN][MAXW16];

/* gen(row, col) fills input row `row` (0 = context row above) */
static void run(int max_v, int w, int alias, J12SAMPLE (*gen)(int, int))
{
  int w16 = (w + 15) & ~15, nin = max_v / 2 + 2, r, x, bad = 0;
  J12SAMPROW inrows[NIN], outS[MAXV], outR[MAXV];
  J12SAMPARRAY outptrS = outS;
  jpeg_component_info comp;

  /* Each input row ends at round16(w) and each output row at
     2 * round16(w), at the page boundary. */
  for (r = 0; r < nin; r++) {
    inrows[r] = inbase[r] + (MAXW16 - w16);
    for (x = 0; x < w16; x++)
      inrows[r][x] = x < w ? gen(r, x) : (J12SAMPLE)(rng() % 4096);
  }
  if (alias == 1) inrows[0] = inrows[1];               /* top of image */
  if (alias == 2) inrows[nin - 1] = inrows[nin - 2];   /* bottom of image */
  for (r = 0; r < nin; r++) memcpy(incopy[r], inrows[r], w16 * 2);
  for (r = 0; r < max_v; r++) {
    outS[r] = outbase[r] + 2 * (MAXW16 - w16);
    outR[r] = outref[r];
  }

  memset(&comp, 0, sizeof(comp));
  comp.downsampled_width = (JDIMENSION)w;
  dinfo.max_v_samp_factor = max_v;
  jsimd12_h2v2_fancy_upsample(&dinfo, &comp, inrows + 1, &outptrS);
  ref_upsample(max_v, (JDIMENSION)w, inrows + 1, outR);

  for (r = 0; r < max_v; r++)
    if (memcmp(outS[r], outR[r], 2 * w * sizeof(J12SAMPLE))) bad |= 1;
  for (r = 0; r < nin; r++)
    if (memcmp(incopy[r], inrows[r], w16 * 2)) bad |= 2;
  nrows += max_v;
  if (bad) {
    if (nfail < 10)
      printf("FAIL [%s] width %d max_v %d alias %d:%s%s\n", phase, w, max_v,
             alias, bad & 1 ? " output != C" : "",
             bad & 2 ? " input row modified" : "");
    nfail++;
  }
}

static J12SAMPLE gen_rand(int r, int x)
{
  (void)r;  (void)x;
  return (J12SAMPLE)(rng() % 4096);
}
static J12SAMPLE gen_max(int r, int x)
{
  (void)r;  (void)x;
  return 4095;
}
static J12SAMPLE gen_edge(int r, int x)
{
  (void)r;  (void)x;
  return (rng() & 1) ? 4095 : 0;
}
static J12SAMPLE gen_rowconst(int r, int x)
{
  (void)x;
  return (J12SAMPLE)((r * 1365) % 4096);
}
static J12SAMPLE gen_spike(int r, int x)
{
  /* 4095 in the first and last columns of each row, 0 elsewhere */
  (void)r;
  return (x == 0 || (x + 1) % 4096 == 0) ? 4095 : 0;
}
static int lastw;
static J12SAMPLE gen_lastcol(int r, int x)
{
  /* a distinct value in the last column, so that its handling is visible */
  return (J12SAMPLE)(x == lastw - 1 ? 4095 - r : (r * 7 + x) % 64);
}

int main(void)
{
  static const int bigw[] = { 255, 256, 257, 1000, 1023, 1024, 1025, 4095,
                              4096, 4097, 8191, 8192, MAXWIDTH };
  int r, w, i, v, a, n;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  dinfo.err = jpeg_std_error(&jerr);
  jpeg_create_decompress(&dinfo);
  if (!jsimd12_set_h2v2_fancy_upsample(&dinfo)) {
    printf("FAILED: the SIMD dispatcher did not select the SIMD "
           "implementation\n");
    return 1;
  }
  printf("dispatcher: SIMD\n");
  for (r = 0; r < NIN; r++)
    inbase[r] = alloc_guarded(MAXW16 * sizeof(J12SAMPLE));
  for (r = 0; r < MAXV; r++) {
    outbase[r] = alloc_guarded(2 * MAXW16 * sizeof(J12SAMPLE));
    outref[r] = malloc(2 * MAXW16 * sizeof(J12SAMPLE));
  }

  for (v = 2; v <= MAXV; v += 2)
    for (a = 0; a < 3; a++) {
      phase = "random, widths 3-200";
      for (w = 3; w <= 200; w++) run(v, w, a, gen_rand);
      phase = "all 4095, widths 3-200";
      for (w = 3; w <= 200; w++) run(v, w, a, gen_max);
      phase = "0/4095, widths 3-200";
      for (w = 3; w <= 200; w++) run(v, w, a, gen_edge);
      phase = "constant rows, widths 3-200";
      for (w = 3; w <= 200; w++) run(v, w, a, gen_rowconst);
      phase = "spikes in first and last columns, widths 3-200";
      for (w = 3; w <= 200; w++) run(v, w, a, gen_spike);
      phase = "distinct last column, widths 3-200";
      for (w = 3; w <= 200; w++) {
        lastw = w;
        run(v, w, a, gen_lastcol);
      }
      phase = "large widths";
      for (i = 0; i < (int)(sizeof(bigw) / sizeof(bigw[0])); i++) {
        run(v, bigw[i], a, gen_rand);
        run(v, bigw[i], a, gen_edge);
      }
    }
  phase = "random widths and data";
  for (n = 0; n < 20000; n++)
    run(2 + 2 * (int)(rng() % 2), 3 + (int)(rng() % 2000), (int)(rng() % 3),
        (n & 1) ? gen_rand : gen_edge);

  printf("%s: %llu output rows, %llu failures\n", nfail ? "FAILED" : "PASSED",
         nrows, nfail);
  jpeg_destroy_decompress(&dinfo);
  return nfail ? 1 : 0;
}
