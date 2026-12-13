/*
 * dsample12_test.c - bit-exactness test for jsimd12_h2v2_downsample_avx2()
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Compares the 12-bit AVX2 h2v2 downsampler with the C h2v2_downsample()
 * function from jcsample.c, which is compiled into this program for 12-bit
 * data precision (by including it.)  For each case, both implementations are
 * given identical copies of the input rows, and the test compares
 *
 *   - the output rows,
 *   - the input rows after downsampling (both implementations replicate the
 *     rightmost sample into the padding of the input rows), and
 *   - guard samples before and after every input and output row.
 *
 * Cases: image widths 1..520 and several large widths, (max_v_samp_factor,
 * v_samp_factor) = (2, 1) and (4, 2), row start offsets of 0..15 samples, and
 * input data that is random 12-bit, random 16-bit, all extremes (-32768 and
 * 32767), and constant.
 */

#define BITS_IN_JSAMPLE  12
#include "jcsample.c"

#include <stdint.h>

EXTERN(void) jsimd12_h2v2_downsample_avx2
  (JDIMENSION image_width, int max_v_samp_factor, JDIMENSION v_samp_factor,
   JDIMENSION width_in_blocks, J12SAMPARRAY input_data,
   J12SAMPARRAY output_data);

#define GUARD  24
#define GUARDVAL  ((J12SAMPLE)0x5A5A)
#define MAXROWS  4

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static uint64_t rng(void)
{
  rs ^= rs >> 12;  rs ^= rs << 25;  rs ^= rs >> 27;
  return rs * 2685821657736338717ULL;
}

static unsigned long long ncases, nsamples, nfail;

static void run_case(j_compress_ptr cinfo, JDIMENSION width, int max_v,
                     int v, int off, int pattern)
{
  jpeg_component_info comp;
  JDIMENSION wblocks = ((width + 1) / 2 + DCTSIZE - 1) / DCTSIZE;
  JDIMENSION incols = wblocks * DCTSIZE * 2, outcols = wblocks * DCTSIZE;
  size_t inlen = GUARD + off + incols + GUARD, outlen = GUARD + off + outcols +
                 GUARD;
  J12SAMPLE *inC[MAXROWS], *inS[MAXROWS], *outC[MAXROWS], *outS[MAXROWS];
  J12SAMPROW rowsInC[MAXROWS], rowsInS[MAXROWS], rowsOutC[MAXROWS],
    rowsOutS[MAXROWS];
  int r, bad = 0;
  size_t i;

  for (r = 0; r < max_v; r++) {
    inC[r] = (J12SAMPLE *)malloc(inlen * sizeof(J12SAMPLE));
    inS[r] = (J12SAMPLE *)malloc(inlen * sizeof(J12SAMPLE));
    outC[r] = (J12SAMPLE *)malloc(outlen * sizeof(J12SAMPLE));
    outS[r] = (J12SAMPLE *)malloc(outlen * sizeof(J12SAMPLE));
    for (i = 0; i < inlen; i++) {
      J12SAMPLE val;
      if (i < GUARD + off || i >= GUARD + off + width) val = GUARDVAL;
      else switch (pattern) {
        case 0:  val = (J12SAMPLE)(rng() % 4096);  break;
        case 1:  val = (J12SAMPLE)(uint16_t)rng();  break;
        case 2:  val = (rng() & 1) ? 32767 : -32768;  break;
        default: val = (J12SAMPLE)(r * 1000 - 1500);
      }
      inC[r][i] = inS[r][i] = val;
    }
    /* Padding beyond image_width is uninitialized in libjpeg; fill it with
       a marker so that a missing expansion is detected. */
    for (i = 0; i < outlen; i++) outC[r][i] = outS[r][i] = GUARDVAL;
    rowsInC[r] = inC[r] + GUARD + off;
    rowsInS[r] = inS[r] + GUARD + off;
    rowsOutC[r] = outC[r] + GUARD + off;
    rowsOutS[r] = outS[r] + GUARD + off;
  }

  cinfo->image_width = width;
  cinfo->max_v_samp_factor = max_v;
  memset(&comp, 0, sizeof(comp));
  comp.v_samp_factor = v;
  comp.width_in_blocks = wblocks;

  h2v2_downsample(cinfo, &comp, rowsInC, rowsOutC);
  jsimd12_h2v2_downsample_avx2(width, max_v, v, wblocks, rowsInS, rowsOutS);
  ncases++;  nsamples += (unsigned long long)outcols * v;

  for (r = 0; r < max_v; r++) {
    if (memcmp(inC[r], inS[r], inlen * sizeof(J12SAMPLE))) bad |= 1;
    if (memcmp(outC[r], outS[r], outlen * sizeof(J12SAMPLE))) bad |= 2;
    for (i = 0; i < GUARD + (size_t)off; i++)
      if (inS[r][i] != GUARDVAL || outS[r][i] != GUARDVAL) bad |= 4;
    for (i = GUARD + off + incols; i < inlen; i++)
      if (inS[r][i] != GUARDVAL) bad |= 4;
    for (i = GUARD + off + (r < v ? outcols : 0); i < outlen; i++)
      if (outS[r][i] != GUARDVAL) bad |= 4;
  }
  if (bad) {
    nfail++;
    if (nfail <= 10)
      printf("FAIL: width=%u max_v=%d v=%d off=%d pattern=%d:%s%s%s\n",
             width, max_v, v, off, pattern, bad & 1 ? " input-rows" : "",
             bad & 2 ? " output" : "", bad & 4 ? " guard" : "");
  }
  for (r = 0; r < max_v; r++) {
    free(inC[r]);  free(inS[r]);  free(outC[r]);  free(outS[r]);
  }
}

int main(void)
{
  struct jpeg_compress_struct cinfo;
  struct jpeg_error_mgr jerr;
  static const JDIMENSION large[] = { 1000, 1023, 1024, 1025, 3008, 4095,
                                      6088, 7216 };
  JDIMENSION w;
  int k, p, off;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }
  cinfo.err = jpeg_std_error(&jerr);
  jpeg_create_compress(&cinfo);
  cinfo.data_precision = 12;
  cinfo.in_color_space = JCS_YCbCr;
  cinfo.input_components = 3;
  jpeg_set_defaults(&cinfo);

  for (p = 0; p < 4; p++)
    for (k = 0; k < 2; k++) {
      int max_v = k ? 4 : 2, v = k ? 2 : 1;
      for (w = 1; w <= 520; w++)
        run_case(&cinfo, w, max_v, v, (int)(w % 16), p);
      for (off = 0; off < 16; off++)
        for (w = 0; w < sizeof(large) / sizeof(large[0]); w++)
          run_case(&cinfo, large[w], max_v, v, off, p);
    }

  jpeg_destroy_compress(&cinfo);
  printf("%s: %llu cases, %llu output samples, %llu failures\n",
         nfail ? "FAILED" : "PASSED", ncases, nsamples, nfail);
  return nfail ? 1 : 0;
}
