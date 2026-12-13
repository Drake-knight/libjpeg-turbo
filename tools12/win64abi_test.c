/*
 * win64abi_test.c - check that the 12-bit SIMD modules preserve the Win64
 *                   callee-saved registers
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * Each 12-bit SIMD module is called through abi_call() (win64abi.asm), which
 * fills xmm6-xmm15, rbx, rbp, rdi, rsi, and r12-r15 with known patterns before
 * the call and records them after the call.  The test fails if any of those
 * registers changed, or if the module's output differs from that of a normal
 * (compiler-generated) call with the same arguments.
 *
 * Build (MinGW-w64):
 *   nasm -fwin64 win64abi.asm -o win64abi.obj
 *   x86_64-w64-mingw32-gcc -O2 -I<src>/src -I<build> -static win64abi_test.c \
 *     win64abi.obj <build>/libjpeg.a -o win64abi_test.exe
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"
#include <stdint.h>

extern int64_t abi_call(void *fn, const int64_t args[6],
                        uint8_t xmm_out[10][16], uint64_t gpr_out[8]);
extern const uint8_t abi_xmm_pattern[10][16];
extern const uint64_t abi_gpr_pattern[8];

EXTERN(void) jsimd12_quantize_avx2(JCOEFPTR, DCTELEM *, DCTELEM *);
EXTERN(void) jsimd12_h2v2_downsample_avx2(JDIMENSION, int, JDIMENSION,
                                          JDIMENSION, J12SAMPARRAY,
                                          J12SAMPARRAY);
EXTERN(int) jsimd12_idct_islow_avx2(void *, JCOEFPTR, J12SAMPARRAY,
                                    JDIMENSION);
EXTERN(int) jsimd12_fdct_islow_avx2(DCTELEM *);
EXTERN(void) jsimd12_extrgb_ycc_convert_avx2(JDIMENSION, J12SAMPARRAY,
                                             J12SAMPIMAGE, JDIMENSION, int);
EXTERN(void) jsimd12_extxrgb_ycc_convert_avx2(JDIMENSION, J12SAMPARRAY,
                                              J12SAMPIMAGE, JDIMENSION, int);
EXTERN(void) jsimd12_ycc_extbgr_convert_avx2(JDIMENSION, J12SAMPIMAGE,
                                             JDIMENSION, J12SAMPARRAY, int);
EXTERN(void) jsimd12_ycc_extrgbx_convert_avx2(JDIMENSION, J12SAMPIMAGE,
                                              JDIMENSION, J12SAMPARRAY, int);
EXTERN(void) jsimd12_h2v2_fancy_upsample_avx2(int, JDIMENSION, J12SAMPARRAY,
                                              J12SAMPARRAY *);

/* Width of the color conversion and upsampling tests:  one 16-pixel block
   and a 5-pixel tail, which exercises the stack buffer used for the last
   pixels of each row. */
#define CW  21
#define CPAD  64

static int nfail;

static void check(const char *name, void *fn, const int64_t args[6],
                  int64_t *ret)
{
  uint8_t xmm[10][16];
  uint64_t gpr[8];
  static const char *gprname[8] =
    { "rbx", "rbp", "rdi", "rsi", "r12", "r13", "r14", "r15" };
  int i, bad = 0;

  memset(xmm, 0, sizeof(xmm));  memset(gpr, 0, sizeof(gpr));
  *ret = abi_call(fn, args, xmm, gpr);
  for (i = 0; i < 10; i++)
    if (memcmp(xmm[i], abi_xmm_pattern[i], 16)) {
      printf("  %s: xmm%d CHANGED\n", name, i + 6);  bad = 1;
    }
  for (i = 0; i < 8; i++)
    if (gpr[i] != abi_gpr_pattern[i]) {
      printf("  %s: %s CHANGED\n", name, gprname[i]);  bad = 1;
    }
  printf("%-30s xmm6-xmm15, rbx, rbp, rdi, rsi, r12-r15: %s\n", name,
         bad ? "FAILED" : "preserved");
  nfail += bad;
}

int main(void)
{
  int64_t args[6], ret;
  int i, r;

  if (!__builtin_cpu_supports("avx2")) {
    printf("SKIP: CPU does not support AVX2\n");
    return 77;
  }

  /* quantize */
  {
    static DCTELEM ws[DCTSIZE2], div[DCTSIZE2 * 4];
    static JCOEF out1[DCTSIZE2], out2[DCTSIZE2];
    for (i = 0; i < DCTSIZE2; i++) {
      ws[i] = (DCTELEM)((i * 7919) % 200001 - 100000);
      div[i] = (DCTELEM)(8 * (i + 1));
    }
    jsimd12_quantize_avx2(out1, div, ws);
    args[0] = (int64_t)(intptr_t)out2;  args[1] = (int64_t)(intptr_t)div;
    args[2] = (int64_t)(intptr_t)ws;  args[3] = args[4] = args[5] = 0;
    check("jsimd12_quantize_avx2", (void *)jsimd12_quantize_avx2, args, &ret);
    if (memcmp(out1, out2, sizeof(out1))) {
      printf("  output differs from direct call\n");  nfail++;
    }
  }

  /* h2v2 downsample (6 arguments:  2 on the stack) */
  {
    static J12SAMPLE in1[2][64], in2[2][64], o1[32], o2[32];
    J12SAMPROW rin1[2] = { in1[0], in1[1] }, rin2[2] = { in2[0], in2[1] };
    J12SAMPROW ro1[1] = { o1 }, ro2[1] = { o2 };
    for (r = 0; r < 2; r++)
      for (i = 0; i < 64; i++)
        in1[r][i] = in2[r][i] = (J12SAMPLE)((r * 64 + i) * 31 % 4096);
    jsimd12_h2v2_downsample_avx2(50, 2, 1, 4, rin1, ro1);
    args[0] = 50;  args[1] = 2;  args[2] = 1;  args[3] = 4;
    args[4] = (int64_t)(intptr_t)rin2;  args[5] = (int64_t)(intptr_t)ro2;
    check("jsimd12_h2v2_downsample_avx2",
          (void *)jsimd12_h2v2_downsample_avx2, args, &ret);
    if (memcmp(o1, o2, sizeof(o1)) || memcmp(in1, in2, sizeof(in1))) {
      printf("  output differs from direct call\n");  nfail++;
    }
  }

  /* IDCT (accepted block and declined block) */
  {
    static int table[DCTSIZE2];
    static JCOEF coef[DCTSIZE2];
    static J12SAMPLE b1[DCTSIZE][DCTSIZE], b2[DCTSIZE][DCTSIZE];
    J12SAMPROW r1[DCTSIZE], r2[DCTSIZE];
    int k, ret1;
    for (k = 0; k < 2; k++) {
      for (i = 0; i < DCTSIZE2; i++) {
        table[i] = 1 + i % 16;
        coef[i] = (JCOEF)(k ? 32767 : (i * 37) % 200 - 100);
      }
      for (r = 0; r < DCTSIZE; r++) {
        r1[r] = b1[r];  r2[r] = b2[r];
      }
      memset(b1, 0, sizeof(b1));  memset(b2, 0, sizeof(b2));
      /* Call through abi_call() first, so that a module that corrupts the
         callee-saved registers is reported rather than crashing the
         compiler-generated code around a direct call. */
      args[0] = (int64_t)(intptr_t)table;  args[1] = (int64_t)(intptr_t)coef;
      args[2] = (int64_t)(intptr_t)r2;  args[3] = 0;  args[4] = args[5] = 0;
      check(k ? "jsimd12_idct_islow_avx2 (declined)" :
                "jsimd12_idct_islow_avx2 (accepted)",
            (void *)jsimd12_idct_islow_avx2, args, &ret);
      if (nfail) break;
      ret1 = jsimd12_idct_islow_avx2(table, coef, r1, 0);
      if ((int)ret != ret1 || memcmp(b1, b2, sizeof(b1)) ||
          ret1 != (k ? 0 : 1)) {
        printf("  output/return value differs (direct %d, abi_call %d)\n",
               ret1, (int)ret);
        nfail++;
      }
    }
  }

  /* forward DCT (accepted block and declined block) */
  {
    static DCTELEM d1[DCTSIZE2], d2[DCTSIZE2];
    int k, ret1;
    for (k = 0; k < 2 && !nfail; k++) {
      for (i = 0; i < DCTSIZE2; i++)
        d1[i] = d2[i] = (DCTELEM)(k ? 30719 : (i * 37) % 4096 - 2048);
      args[0] = (int64_t)(intptr_t)d2;  args[1] = args[2] = args[3] = 0;
      args[4] = args[5] = 0;
      check(k ? "jsimd12_fdct_islow_avx2 (declined)" :
                "jsimd12_fdct_islow_avx2 (accepted)",
            (void *)jsimd12_fdct_islow_avx2, args, &ret);
      if (nfail) break;
      ret1 = jsimd12_fdct_islow_avx2(d1);
      if ((int)ret != ret1 || memcmp(d1, d2, sizeof(d1)) ||
          ret1 != (k ? 0 : 1)) {
        printf("  output/return value differs (direct %d, abi_call %d)\n",
               ret1, (int)ret);
        nfail++;
      }
    }
  }

  /* RGB-to-YCbCr (5 arguments:  1 on the stack), 3 and 4 samples/pixel */
  {
    static J12SAMPLE in[2][CW * 4], o1[3][3][CPAD], o2[3][3][CPAD];
    J12SAMPROW ir[2] = { in[0], in[1] }, r1[3][3], r2[3][3];
    J12SAMPARRAY a1[3], a2[3];
    void *fn[2] = { (void *)jsimd12_extrgb_ycc_convert_avx2,
                    (void *)jsimd12_extxrgb_ycc_convert_avx2 };
    const char *name[2] = { "jsimd12_extrgb_ycc_convert_avx2",
                            "jsimd12_extxrgb_ycc_convert_avx2" };
    int k, c;
    for (r = 0; r < 2; r++)
      for (i = 0; i < CW * 4; i++)
        in[r][i] = (J12SAMPLE)((r * 977 + i * 61) % 65536);
    for (c = 0; c < 3; c++) {
      for (r = 0; r < 3; r++) {
        r1[c][r] = o1[c][r];  r2[c][r] = o2[c][r];
      }
      a1[c] = r1[c];  a2[c] = r2[c];
    }
    for (k = 0; k < 2 && !nfail; k++) {
      memset(o1, 0, sizeof(o1));  memset(o2, 0, sizeof(o2));
      args[0] = CW;  args[1] = (int64_t)(intptr_t)ir;
      args[2] = (int64_t)(intptr_t)a2;  args[3] = 1;  args[4] = 2;
      args[5] = 0;
      check(name[k], fn[k], args, &ret);
      if (nfail) break;
      ((void (*)(JDIMENSION, J12SAMPARRAY, J12SAMPIMAGE, JDIMENSION, int))
       fn[k]) (CW, ir, a1, 1, 2);
      if (memcmp(o1, o2, sizeof(o1))) {
        printf("  output differs from direct call\n");  nfail++;
      }
    }
  }

  /* YCbCr-to-RGB (5 arguments:  1 on the stack), 3 and 4 samples/pixel */
  {
    static J12SAMPLE pl[3][3][CPAD], o1[2][CW * 4], o2[2][CW * 4];
    J12SAMPROW pr[3][3], or1[2] = { o1[0], o1[1] }, or2[2] = { o2[0], o2[1] };
    J12SAMPARRAY pa[3];
    void *fn[2] = { (void *)jsimd12_ycc_extbgr_convert_avx2,
                    (void *)jsimd12_ycc_extrgbx_convert_avx2 };
    const char *name[2] = { "jsimd12_ycc_extbgr_convert_avx2",
                            "jsimd12_ycc_extrgbx_convert_avx2" };
    int k, c;
    for (c = 0; c < 3; c++) {
      for (r = 0; r < 3; r++) {
        for (i = 0; i < CPAD; i++)
          pl[c][r][i] = (J12SAMPLE)((c * 1301 + r * 401 + i * 97) % 4096);
        pr[c][r] = pl[c][r];
      }
      pa[c] = pr[c];
    }
    for (k = 0; k < 2 && !nfail; k++) {
      memset(o1, 0, sizeof(o1));  memset(o2, 0, sizeof(o2));
      args[0] = CW;  args[1] = (int64_t)(intptr_t)pa;  args[2] = 1;
      args[3] = (int64_t)(intptr_t)or2;  args[4] = 2;  args[5] = 0;
      check(name[k], fn[k], args, &ret);
      if (nfail) break;
      ((void (*)(JDIMENSION, J12SAMPIMAGE, JDIMENSION, J12SAMPARRAY, int))
       fn[k]) (CW, pa, 1, or1, 2);
      if (memcmp(o1, o2, sizeof(o1))) {
        printf("  output differs from direct call\n");  nfail++;
      }
    }
  }

  /* h2v2 fancy upsampling */
  if (!nfail) {
    static J12SAMPLE in[4][CPAD], o1[2][2 * CPAD], o2[2][2 * CPAD];
    J12SAMPROW ir[4] = { in[0], in[1], in[2], in[3] };
    J12SAMPROW r1[2] = { o1[0], o1[1] }, r2[2] = { o2[0], o2[1] };
    J12SAMPARRAY p1 = r1, p2 = r2;
    for (r = 0; r < 4; r++)
      for (i = 0; i < CPAD; i++)
        in[r][i] = (J12SAMPLE)((r * 733 + i * 89) % 4096);
    args[0] = 2;  args[1] = CW;  args[2] = (int64_t)(intptr_t)(ir + 1);
    args[3] = (int64_t)(intptr_t)&p2;  args[4] = args[5] = 0;
    check("jsimd12_h2v2_fancy_upsample_avx2",
          (void *)jsimd12_h2v2_fancy_upsample_avx2, args, &ret);
    if (!nfail) {
      jsimd12_h2v2_fancy_upsample_avx2(2, CW, ir + 1, &p1);
      if (memcmp(o1, o2, sizeof(o1))) {
        printf("  output differs from direct call\n");  nfail++;
      }
    }
  }

  printf("%s\n", nfail ? "FAILED" : "PASSED");
  return nfail ? 1 : 0;
}
