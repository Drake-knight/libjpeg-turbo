/*
 * deconv12_test.c - bit-exactness test for the 12-bit AVX2 YCbCr-to-RGB color
 *                   converters
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Two decompressors are started on a 12-bit JPEG image, one with the SIMD
 * extensions and one with JSIMD_FORCENONE=1, and their color converters
 * (cinfo->cconvert->color_convert_12, i.e. the SIMD wrapper and the C
 * implementation) are applied to the same component rows, for every RGB pixel
 * format.  The test fails if any output sample differs or if the SIMD
 * implementation writes any sample beyond the end of an output row (each
 * output row ends at a page boundary, and the next page is inaccessible, so
 * such a write crashes the program.)  The component rows are padded to a
 * multiple of 32 samples, as the library pads them.  Inputs are in [0, 4095]
 * (the range that the library produces) and include every (Cb, Cr) pair, with
 * Y = 0, 4095, and random, in three pixel formats, extreme values, and random
 * data, for widths 1-130 and several larger widths.
 *
 *   deconv12_test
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
#define INLEN  (((MAXWIDTH + 31) & ~31))
#define NROWS  3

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

static struct jpeg_decompress_struct dsimd[NFMTS], dc[NFMTS];
static struct jpeg_error_mgr jerr;
static unsigned char *jpegbuf;
static unsigned long jpegsize;
static J12SAMPLE in[3][NROWS + 1][INLEN];
static J12SAMPROW outS[NFMTS][NROWS], outC[NFMTS][NROWS];

/* Compress a small 12-bit 4:4:4 JPEG image in memory. */
static void make_jpeg(void)
{
  struct jpeg_compress_struct c;
  J12SAMPLE row[16 * 3];
  J12SAMPROW rp[1] = { row };
  int y, x;

  c.err = jpeg_std_error(&jerr);
  jpeg_create_compress(&c);
  jpeg_mem_dest(&c, &jpegbuf, &jpegsize);
  c.image_width = 16;  c.image_height = 16;
  c.input_components = 3;  c.in_color_space = JCS_RGB;
  c.data_precision = 12;
  jpeg_set_defaults(&c);
  c.comp_info[0].h_samp_factor = c.comp_info[0].v_samp_factor = 1;
  jpeg_start_compress(&c, TRUE);
  for (y = 0; y < 16; y++) {
    for (x = 0; x < 16 * 3; x++) row[x] = (J12SAMPLE)((x * 97 + y) % 4096);
    jpeg12_write_scanlines(&c, rp, 1);
  }
  jpeg_finish_compress(&c);
  jpeg_destroy_compress(&c);
}

static void start(struct jpeg_decompress_struct *d, const struct fmt *fm,
                  int simd)
{
  d->err = jpeg_std_error(&jerr);
  jpeg_create_decompress(d);
  jpeg_mem_src(d, jpegbuf, jpegsize);
  jpeg_read_header(d, TRUE);
  d->out_color_space = fm->cs;
#ifdef _WIN32
  _putenv(simd ? "JSIMD_FORCENONE=" : "JSIMD_FORCENONE=1");
#else
  if (simd) unsetenv("JSIMD_FORCENONE");
  else setenv("JSIMD_FORCENONE", "1", 1);
#endif
  jpeg_start_decompress(d);
}

/* Convert input rows irow..irow+nrows-1 (width w) with both implementations
   and compare. */
static void run(int f, int w, int nrows, int irow)
{
  J12SAMPARRAY ib[3];
  J12SAMPROW rows[3][NROWS + 1], oS[NROWS], oC[NROWS];
  int ci, r, n = w * fmts[f].ps, bad = 0;

  for (ci = 0; ci < 3; ci++) {
    for (r = 0; r < NROWS + 1; r++) rows[ci][r] = in[ci][r];
    ib[ci] = rows[ci];
  }
  /* Each output row must end at the page boundary for this width. */
  for (r = 0; r < nrows; r++) {
    oS[r] = outS[f][r] + (size_t)(MAXWIDTH - w) * fmts[f].ps;
    oC[r] = outC[f][r] + (size_t)(MAXWIDTH - w) * fmts[f].ps;
    memset(oS[r], 0x5A, n * sizeof(J12SAMPLE));
    memset(oC[r], 0xA5, n * sizeof(J12SAMPLE));
  }
  dsimd[f].output_width = dc[f].output_width = (JDIMENSION)w;
  (*dsimd[f].cconvert->color_convert_12) (&dsimd[f], ib, (JDIMENSION)irow,
                                           oS, nrows);
  (*dc[f].cconvert->color_convert_12) (&dc[f], ib, (JDIMENSION)irow, oC,
                                       nrows);
  for (r = 0; r < nrows; r++)
    if (memcmp(oS[r], oC[r], n * sizeof(J12SAMPLE))) bad = 1;
  npixels += (unsigned long long)w * nrows;
  if (bad) {
    if (nfail < 10)
      printf("FAIL [%s] %s width %d rows %d input_row %d: output != C\n",
             phase, fmts[f].name, w, nrows, irow);
    nfail++;
  }
}

static void fill_rand(void)
{
  int ci, r, x;
  for (ci = 0; ci < 3; ci++)
    for (r = 0; r < NROWS + 1; r++)
      for (x = 0; x < INLEN; x++) in[ci][r][x] = (J12SAMPLE)(rng() % 4096);
}

static void fill_edge(void)
{
  static const int v[] = { 0, 4095, 2048, 2047, 1, 4094 };
  int ci, r, x;
  for (ci = 0; ci < 3; ci++)
    for (r = 0; r < NROWS + 1; r++)
      for (x = 0; x < INLEN; x++) in[ci][r][x] = (J12SAMPLE)v[rng() % 6];
}

int main(void)
{
  static const int bigw[] = { 255, 256, 257, 1000, 1023, 4095, 4096, 4097,
                              MAXWIDTH };
  int f, w, i, cb, r;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  make_jpeg();
  for (f = 0; f < NFMTS; f++) {
    start(&dc[f], &fmts[f], 0);
    start(&dsimd[f], &fmts[f], 1);
    if (dsimd[f].cconvert->color_convert_12 ==
        dc[f].cconvert->color_convert_12) {
      printf("FAILED: %s: the SIMD color converter was not selected\n",
             fmts[f].name);
      return 1;
    }
    for (r = 0; r < NROWS; r++) {
      outS[f][r] = alloc_guarded((size_t)MAXWIDTH * fmts[f].ps *
                                 sizeof(J12SAMPLE));
      outC[f][r] = alloc_guarded((size_t)MAXWIDTH * fmts[f].ps *
                                 sizeof(J12SAMPLE));
    }
  }
  printf("dispatcher: SIMD for all %d RGB pixel formats\n", NFMTS);

  for (f = 0; f < NFMTS; f++) {
    phase = "random, widths 1-130";
    for (w = 1; w <= 130; w++) {
      fill_rand();
      run(f, w, 1 + w % NROWS, w % 2);
    }
    phase = "extreme values, widths 1-130";
    for (w = 1; w <= 130; w++) {
      fill_edge();
      run(f, w, NROWS, 1);
    }
    phase = "large widths";
    for (i = 0; i < (int)(sizeof(bigw) / sizeof(bigw[0])); i++) {
      fill_rand();
      run(f, bigw[i], NROWS, i % 2);
    }
  }

  /* Every (Cb, Cr) pair:  row r of the Cb component is constant (cb), the Cr
     component takes every value, and Y is 0, 4095, or random. */
  phase = "every (Cb, Cr) pair";
  for (f = 0; f < NFMTS; f++) {
    if (fmts[f].cs != JCS_EXT_RGB && fmts[f].cs != JCS_EXT_BGRX &&
        fmts[f].cs != JCS_EXT_XRGB)
      continue;
    for (cb = 0; cb < 4096; cb++) {
      int x;
      for (x = 0; x < INLEN; x++) {
        in[0][0][x] = (J12SAMPLE)(cb % 3 == 0 ? 0 :
                                  (cb % 3 == 1 ? 4095 : rng() % 4096));
        in[1][0][x] = (J12SAMPLE)cb;
        in[2][0][x] = (J12SAMPLE)(x % 4096);
      }
      run(f, 4096, 1, 0);
    }
  }

  printf("%s: %llu pixels, %llu failures\n", nfail ? "FAILED" : "PASSED",
         npixels, nfail);
  for (f = 0; f < NFMTS; f++) {
    jpeg_abort_decompress(&dc[f]);  jpeg_destroy_decompress(&dc[f]);
    jpeg_abort_decompress(&dsimd[f]);  jpeg_destroy_decompress(&dsimd[f]);
  }
  free(jpegbuf);
  return nfail ? 1 : 0;
}
