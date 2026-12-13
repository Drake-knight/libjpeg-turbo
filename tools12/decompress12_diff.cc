/*
 * Copyright (C) 2021-2026 D. R. Commander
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

/* Differential fuzzer for 12-bit lossy decompression, derived from
   fuzz/decompress.cc.  The input is decompressed to 12-bit samples by two
   TurboJPEG instances, one with the SIMD extensions enabled and one with
   JSIMD_FORCENONE=1, and the program aborts if the return codes or the output
   images differ.  Fuzzed (corrupt) JPEG images can contain DCT coefficients
   whose dequantized values are far outside of the range that occurs in valid
   images, which exercises the fallback from the 12-bit SIMD IDCT to the C
   IDCT.  8-bit lossy JPEG images are also decompressed to 12-bit samples, in
   which case the SIMD IDCT must not be used. */

#include "../src/turbojpeg.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>


#define NUMPF  4


static int decompress(tjhandle handle, int simd, const uint8_t *data,
                      size_t size, int pfi, int pf, short **dst, size_t *dstLen)
{
  int width, height, w, h, ret;

  if (simd) unsetenv("JSIMD_FORCENONE");
  else setenv("JSIMD_FORCENONE", "1", 1);
  *dst = NULL;  *dstLen = 0;
  tj3DecompressHeader(handle, data, size);
  width = tj3Get(handle, TJPARAM_JPEGWIDTH);
  height = tj3Get(handle, TJPARAM_JPEGHEIGHT);
  if (width < 1 || height < 1 || (uint64_t)width * height > 1048576 ||
      tj3Get(handle, TJPARAM_LOSSLESS) ||
      tj3Get(handle, TJPARAM_PRECISION) > 12)
    return -2;
  w = width;  h = height;
  tj3Set(handle, TJPARAM_BOTTOMUP, pfi == 0);
  tj3Set(handle, TJPARAM_FASTUPSAMPLE, pfi == 2);
  tj3Set(handle, TJPARAM_FASTDCT, 0);           /* accurate integer IDCT */
  tj3Set(handle, TJPARAM_SCANLIMIT, 100);
  tj3SetScalingFactor(handle, TJUNSCALED);
  tj3SetCroppingRegion(handle, TJUNCROPPED);
  *dstLen = (size_t)w * h * tjPixelSize[pf];
  if ((*dst = (short *)tj3Alloc(*dstLen * sizeof(short))) == NULL) abort();
  /* Make the contents of the output buffer deterministic, even if the
     decompression stops early. */
  memset(*dst, 0, *dstLen * sizeof(short));
  ret = tj3Decompress12(handle, data, size, *dst, 0, pf);
  return ret;
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static tjhandle hSIMD = NULL, hC = NULL;
  static const int pixelFormats[NUMPF] = {
    TJPF_RGB, TJPF_BGRX, TJPF_GRAY, TJPF_XRGB
  };
  int pfi;

  if (!hSIMD && (hSIMD = tj3Init(TJINIT_DECOMPRESS)) == NULL) abort();
  if (!hC && (hC = tj3Init(TJINIT_DECOMPRESS)) == NULL) abort();

  for (pfi = 0; pfi < NUMPF; pfi++) {
    short *dS = NULL, *dC = NULL;
    size_t lS = 0, lC = 0;
    int rS = decompress(hSIMD, 1, data, size, pfi, pixelFormats[pfi], &dS,
                        &lS);
    int rC = decompress(hC, 0, data, size, pfi, pixelFormats[pfi], &dC, &lC);
    unsetenv("JSIMD_FORCENONE");
    if (rS != rC || lS != lC ||
        (lS && memcmp(dS, dC, lS * sizeof(short)))) {
      fprintf(stderr, "MISMATCH: pf=%d SIMD rc=%d len=%zu, C rc=%d len=%zu\n",
              pixelFormats[pfi], rS, lS, rC, lC);
      abort();
    }
    tj3Free(dS);  tj3Free(dC);
    if (rS == -2) break;
  }
  return 0;
}
