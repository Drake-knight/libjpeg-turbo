/*
 * Copyright (C) 2021, 2023-2026 D. R. Commander
 * Copyright (C) 2025 Leslie P. Polzer
 * Copyright (C) 2026 Vishal Jakhar
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 *   this list of conditions and the following disclaimer.
 * - Redistributions in binary form must reproduce the above copyright notice,
 *   this list of conditions and the following disclaimer in the documentation
 *   and/or other materials provided with the distribution.
 * - Neither the name of the libjpeg-turbo Project nor the names of its
 *   contributors may be used to endorse or promote products derived from this
 *   software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS",
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

/* Differential fuzzer for 12-bit lossy compression, derived from
   fuzz/compress12.cc.  Each input is compressed with the same parameters by
   two TurboJPEG instances, one with the SIMD extensions enabled and one with
   JSIMD_FORCENONE=1, and the program aborts if the JPEG images differ.  Like
   compress12.cc, it feeds raw fuzzer bytes to tj3Compress12() as samples when
   the input is not a valid image, so out-of-range (unmasked) 16-bit samples
   reach the forward DCT and quantizer. */

#include "../src/turbojpeg.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>


extern "C" short *
_tj3LoadImageFromFileHandle12(tjhandle handle, FILE *file, int *width,
                              int align, int *height, int *pixelFormat);


#define NUMTESTS  9

struct test {
  int bottomUp;
  enum TJPF pf;
  int colorspace;
  enum TJSAMP subsamp;
  int fastDCT, quality, progressive, arithmetic, restartRows;
};


static int compress(tjhandle handle, int simd, const struct test *t,
                    const short *srcBuf, int width, int height, int pf,
                    unsigned char **dstBuf, size_t *dstSize)
{
  if (simd) unsetenv("JSIMD_FORCENONE");
  else setenv("JSIMD_FORCENONE", "1", 1);
  tj3Set(handle, TJPARAM_BOTTOMUP, t->bottomUp);
  tj3Set(handle, TJPARAM_COLORSPACE, t->colorspace);
  tj3Set(handle, TJPARAM_FASTDCT, t->fastDCT);
  tj3Set(handle, TJPARAM_PROGRESSIVE, t->progressive);
  tj3Set(handle, TJPARAM_ARITHMETIC, t->arithmetic);
  tj3Set(handle, TJPARAM_RESTARTROWS, t->restartRows);
  tj3Set(handle, TJPARAM_MAXPIXELS, 1048576);
  tj3Set(handle, TJPARAM_SUBSAMP, t->subsamp);
  tj3Set(handle, TJPARAM_QUALITY, t->quality);
  *dstBuf = NULL;  *dstSize = 0;
  return tj3Compress12(handle, srcBuf, width, 0, height, pf, dstBuf, dstSize);
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static tjhandle hSIMD = NULL, hC = NULL;
  short *imgBuf = NULL, *srcBuf;
  int width = 0, height = 0, ti;
  FILE *file = NULL;
  struct test tests[NUMTESTS] = {
    /*
      BU Pixel      JPEG          Subsampling  Fst Qual Prg Ari Rst
         Format     Colorspace    Level        DCT              Rows */
    { 0, TJPF_RGB,  TJCS_YCbCr,   TJSAMP_444,  1,  100, 0,  0,  0 },
    { 0, TJPF_BGR,  TJCS_DEFAULT, TJSAMP_422,  0,  90,  0,  0,  0 },
    { 0, TJPF_RGBX, TJCS_RGB,     TJSAMP_420,  0,  75,  0,  1,  1 },
    { 0, TJPF_BGRA, TJCS_DEFAULT, TJSAMP_411,  0,  50,  0,  0,  0 },
    { 0, TJPF_XRGB, TJCS_GRAY,    TJSAMP_GRAY, 0,  25,  0,  0,  0 },
    { 0, TJPF_GRAY, TJCS_DEFAULT, TJSAMP_GRAY, 0,  10,  1,  0,  0 },
    { 1, TJPF_CMYK, TJCS_YCCK,    TJSAMP_440,  0,  1,   1,  1,  1 },
    { 0, TJPF_GRAY, TJCS_DEFAULT, TJSAMP_GRAY, 1,  1,   0,  0,  0 },
    { 0, TJPF_RGB,  TJCS_RGB,     TJSAMP_444,  1,  1,   0,  0,  0 }
  };

  if (!hSIMD && (hSIMD = tj3Init(TJINIT_COMPRESS)) == NULL) abort();
  if (!hC && (hC = tj3Init(TJINIT_COMPRESS)) == NULL) abort();
  if ((file = fmemopen((void *)data, size, "r")) == NULL)
    return 0;

  for (ti = 0; ti < NUMTESTS; ti++) {
    int pf = tests[ti].pf, rS, rC;
    unsigned char *dS = NULL, *dC = NULL;
    size_t sS = 0, sC = 0;

    fseek(file, 0, SEEK_SET);
    if ((imgBuf = _tj3LoadImageFromFileHandle12(hSIMD, file, &width, 1,
                                                &height, &pf)) == NULL) {
      size_t required_size;
      if (size < 2) continue;
      width = (data[0] % 64) + 8;
      height = (data[1] % 64) + 8;
      required_size = 2 + (size_t)width * height * tjPixelSize[pf] * 2;
      if (size < required_size) {
        width = 8;  height = 8;
        required_size = 2 + (size_t)width * height * tjPixelSize[pf] * 2;
        if (size < required_size) continue;
      }
      srcBuf = (short *)(data + 2);
    } else
      srcBuf = imgBuf;

    if (imgBuf) {
      /* Loading an image may store metadata (such as a PNG's ICC profile) in
         the handle, so load the image with the other handle as well. */
      int w2 = 0, h2 = 0, pf2 = tests[ti].pf;
      short *imgBuf2;
      fseek(file, 0, SEEK_SET);
      imgBuf2 = _tj3LoadImageFromFileHandle12(hC, file, &w2, 1, &h2, &pf2);
      if (!imgBuf2 || w2 != width || h2 != height || pf2 != pf) abort();
      tj3Free(imgBuf2);
    } else {
      /* Raw samples:  make sure that neither handle has an ICC profile from
         a previous input. */
      tj3SetICCProfile(hSIMD, NULL, 0);
      tj3SetICCProfile(hC, NULL, 0);
    }

    rS = compress(hSIMD, 1, &tests[ti], srcBuf, width, height, pf, &dS, &sS);
    rC = compress(hC, 0, &tests[ti], srcBuf, width, height, pf, &dC, &sC);
    unsetenv("JSIMD_FORCENONE");
    if (rS != rC || (rS == 0 && (sS != sC || memcmp(dS, dC, sS)))) {
      fprintf(stderr, "MISMATCH: test %d (%dx%d pf=%d): SIMD rc=%d size=%zu, "
              "C rc=%d size=%zu\n", ti, width, height, pf, rS, sS, rC, sC);
      abort();
    }
    tj3Free(dS);  tj3Free(dC);
    tj3Free(imgBuf);  imgBuf = NULL;
  }
  fclose(file);
  return 0;
}
