/*
 * color12_test.c - bit-exactness test for the 12-bit AVX2 RGB-to-YCbCr color
 *                  converters
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Two compressors are started with 12-bit data precision, one with the SIMD
 * extensions and one with JSIMD_FORCENONE=1, and their color converters
 * (cinfo->cconvert->color_convert_12, i.e. the SIMD wrapper and the C
 * implementation) are applied to the same rows, for every RGB pixel format.
 * The test fails if
 *   - any output sample differs,
 *   - the SIMD implementation modifies any output sample beyond the end of the
 *     row rounded up to a multiple of 16 samples, or
 *   - the SIMD implementation reads any input sample beyond the end of the row
 *     (each input row ends at a page boundary, and the next page is
 *     inaccessible, so such a read crashes the program.)
 * Inputs include out-of-range 16-bit samples (which both implementations mask
 * to 12 bits), every 12-bit value of each channel, and random data, for widths
 * 1-130 and several larger widths.
 *
 *   color12_test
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

#define MAXWIDTH  4100
#define NROWS  3
#define GUARDVAL  ((J12SAMPLE)0x5A5A)
#define OUTLEN  (((MAXWIDTH + 31) & ~31) + 64)

static unsigned long long npixels, nfail;
static const char *phase = "";

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rng(void)
{
  rs ^= rs >> 12;  rs ^= rs << 25;  rs ^= rs >> 27;
  return rs * 2685821657736338717ULL;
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

struct fmt {
  J_COLOR_SPACE cs;
  const char *name;
  int ps;
};

static const struct fmt fmts[] = {
  { JCS_RGB, "RGB", RGB_PIXELSIZE },
  { JCS_EXT_RGB, "EXT_RGB", 3 }, { JCS_EXT_RGBX, "EXT_RGBX", 4 },
  { JCS_EXT_BGR, "EXT_BGR", 3 }, { JCS_EXT_BGRX, "EXT_BGRX", 4 },
  { JCS_EXT_XBGR, "EXT_XBGR", 4 }, { JCS_EXT_XRGB, "EXT_XRGB", 4 },
  { JCS_EXT_RGBA, "EXT_RGBA", 4 }, { JCS_EXT_BGRA, "EXT_BGRA", 4 },
  { JCS_EXT_ABGR, "EXT_ABGR", 4 }, { JCS_EXT_ARGB, "EXT_ARGB", 4 }
};
#define NFMTS  ((int)(sizeof(fmts) / sizeof(fmts[0])))

static struct jpeg_compress_struct csimd[NFMTS], cc[NFMTS];
static struct jpeg_error_mgr jerr;
static J12SAMPROW inrow[NFMTS][NROWS];
static J12SAMPLE outS[3][NROWS + 1][OUTLEN], outC[3][NROWS + 1][OUTLEN];

static void start(struct jpeg_compress_struct *c, const struct fmt *fm,
                  int simd)
{
  static unsigned char *buf;
  static unsigned long size;

  c->err = jpeg_std_error(&jerr);
  jpeg_create_compress(c);
  jpeg_mem_dest(c, &buf, &size);
  c->image_width = MAXWIDTH;
  c->image_height = 16;
  c->input_components = fm->ps;
  c->in_color_space = fm->cs;
  c->data_precision = 12;
  jpeg_set_defaults(c);
  jpeg_set_colorspace(c, JCS_YCbCr);
#ifdef _WIN32
  _putenv(simd ? "JSIMD_FORCENONE=" : "JSIMD_FORCENONE=1");
#else
  if (simd) unsetenv("JSIMD_FORCENONE");
  else setenv("JSIMD_FORCENONE", "1", 1);
#endif
  jpeg_start_compress(c, TRUE);
}

/* Convert rows 0..nrows-1 of fmt f (width w), output starting at output row
   orow, with both implementations, and compare. */
static void run(int f, int w, int nrows, int orow)
{
  J12SAMPARRAY obS[3], obC[3];
  J12SAMPROW rowsS[3][NROWS + 1], rowsC[3][NROWS + 1];
  int ci, r, x, w16 = (w + 15) & ~15, bad = 0;

  for (ci = 0; ci < 3; ci++) {
    for (r = 0; r < NROWS + 1; r++) {
      for (x = 0; x < OUTLEN; x++)
        outS[ci][r][x] = outC[ci][r][x] = GUARDVAL;
      rowsS[ci][r] = outS[ci][r];  rowsC[ci][r] = outC[ci][r];
    }
    obS[ci] = rowsS[ci];  obC[ci] = rowsC[ci];
  }
  /* Each input row must end at the page boundary for this width. */
  {
    J12SAMPROW in[NROWS];
    for (r = 0; r < nrows; r++)
      in[r] = inrow[f][r] + (size_t)(MAXWIDTH - w) * fmts[f].ps;
    csimd[f].image_width = cc[f].image_width = (JDIMENSION)w;
    (*csimd[f].cconvert->color_convert_12) (&csimd[f], in, obS,
                                             (JDIMENSION)orow, nrows);
    (*cc[f].cconvert->color_convert_12) (&cc[f], in, obC, (JDIMENSION)orow,
                                         nrows);
  }
  for (ci = 0; ci < 3; ci++)
    for (r = 0; r < NROWS + 1; r++) {
      int used = r >= orow && r < orow + nrows;
      for (x = 0; x < OUTLEN; x++) {
        if (used && x < w) {
          if (outS[ci][r][x] != outC[ci][r][x]) bad |= 1;
        } else if ((!used || x >= w16) && outS[ci][r][x] != GUARDVAL)
          bad |= 2;
      }
    }
  npixels += (unsigned long long)w * nrows;
  if (bad) {
    if (nfail < 10)
      printf("FAIL [%s] %s width %d rows %d output_row %d:%s%s\n", phase,
             fmts[f].name, w, nrows, orow, bad & 1 ? " output != C" : "",
             bad & 2 ? " wrote beyond padded row" : "");
    nfail++;
  }
}

/* Fill the last w pixels of each input row of format f (the samples that
   will be read) using gen(row, pixel, channel offset). */
static void fill(int f, int w, J12SAMPLE (*gen)(int, int, int))
{
  int r, x, c, ps = fmts[f].ps;
  for (r = 0; r < NROWS; r++) {
    J12SAMPROW p = inrow[f][r] + (size_t)(MAXWIDTH - w) * ps;
    for (x = 0; x < w; x++)
      for (c = 0; c < ps; c++)
        p[x * ps + c] = gen(r, x, c);
  }
}

static J12SAMPLE gen_rand16(int r, int x, int c)
{
  (void)r;  (void)x;  (void)c;
  return (J12SAMPLE)rng();
}
static J12SAMPLE gen_rand12(int r, int x, int c)
{
  (void)r;  (void)x;  (void)c;
  return (J12SAMPLE)(rng() % 4096);
}
static J12SAMPLE gen_edge(int r, int x, int c)
{
  static const int v[] = { 0, 4095, 4096, 0x0FFF | 0x7000, -1, -32768, 32767,
                           2048, 1, 4094 };
  (void)r;  (void)x;  (void)c;
  return (J12SAMPLE)v[rng() % 10];
}
static int sweep_ch;
static J12SAMPLE gen_sweep(int r, int x, int c)
{
  /* Channel offset sweep_ch takes every value 0..4095 (row 0), with the other
     channels 0 (row 0), 4095 (row 1), or random (row 2); row 2 also adds
     4096 * random to every sample (masked off by both implementations.) */
  int v = c == sweep_ch ? x % 4096 :
          (r == 0 ? 0 : (r == 1 ? 4095 : (int)(rng() % 4096)));
  if (r == 2) v += 4096 * (int)(rng() % 16);
  return (J12SAMPLE)v;
}

int main(void)
{
  static const int bigw[] = { 255, 256, 257, 1000, 1023, 4095, 4096, 4097,
                              MAXWIDTH };
  int f, w, i, n;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  for (f = 0; f < NFMTS; f++) {
    int r;
    start(&cc[f], &fmts[f], 0);
    start(&csimd[f], &fmts[f], 1);
    if (csimd[f].cconvert->color_convert_12 ==
        cc[f].cconvert->color_convert_12) {
      printf("FAILED: %s: the SIMD color converter was not selected\n",
             fmts[f].name);
      return 1;
    }
    for (r = 0; r < NROWS; r++)
      inrow[f][r] = alloc_guarded((size_t)MAXWIDTH * fmts[f].ps *
                                  sizeof(J12SAMPLE));
  }
  printf("dispatcher: SIMD for all %d RGB pixel formats\n", NFMTS);

  for (f = 0; f < NFMTS; f++) {
    phase = "random 16-bit, widths 1-130";
    for (w = 1; w <= 130; w++) {
      fill(f, w, gen_rand16);
      run(f, w, 1 + w % NROWS, w % 2);
    }
    phase = "random 12-bit, widths 1-130";
    for (w = 1; w <= 130; w++) {
      fill(f, w, gen_rand12);
      run(f, w, NROWS, 0);
    }
    phase = "extreme values, widths 1-130";
    for (w = 1; w <= 130; w++) {
      fill(f, w, gen_edge);
      run(f, w, NROWS, 1);
    }
    phase = "large widths";
    for (i = 0; i < (int)(sizeof(bigw) / sizeof(bigw[0])); i++) {
      fill(f, bigw[i], (i & 1) ? gen_rand12 : gen_rand16);
      run(f, bigw[i], NROWS, i % 2);
    }
    phase = "every 12-bit value of each channel";
    for (sweep_ch = 0; sweep_ch < fmts[f].ps; sweep_ch++) {
      fill(f, 4096, gen_sweep);
      run(f, 4096, NROWS, 0);
    }
    phase = "random 16-bit, width 4097";
    for (n = 0; n < 40; n++) {
      fill(f, 4097, gen_rand16);
      run(f, 4097, NROWS, 1);
    }
  }

  printf("%s: %llu pixels, %llu failures\n", nfail ? "FAILED" : "PASSED",
         npixels, nfail);
  for (f = 0; f < NFMTS; f++) {
    jpeg_abort_compress(&cc[f]);  jpeg_destroy_compress(&cc[f]);
    jpeg_abort_compress(&csimd[f]);  jpeg_destroy_compress(&csimd[f]);
  }
  return nfail ? 1 : 0;
}
