;
; YCbCr-to-RGB Color Conversion for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; This file implements the same algorithm as the 12-bit instance of
; ycc_rgb_convert() in jdcolext.c, for each RGB pixel format.  The C
; implementation uses tables of scaled products (see build_ycc_rgb_table() in
; jdcolor.c) and a range limit table, and this implementation computes the
; same values arithmetically, so the output is identical (see
; jdcolext12-avx2.asm.)  With 4-sample pixels, the fourth sample is set to
; MAXJ12SAMPLE, as in the C implementation.

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------

%define SCALEBITS  16

F_0_344 equ 22554                ; FIX(0.34414)
F_0_714 equ 46802                ; FIX(0.71414)
F_1_402 equ 91881                ; FIX(1.40200)
F_1_772 equ 116130               ; FIX(1.77200)
F_0_402 equ (F_1_402 - 65536)    ; FIX(1.40200) - FIX(1)
F_0_285 equ (65536 - F_0_714)    ; FIX(1) - FIX(0.71414)
F_0_228 equ ((131072 - F_1_772) / 2)  ; (FIX(2) - FIX(1.77200)) / 2 (exact)

; --------------------------------------------------------------------------
    SECTION     SEG_CONST

    ALIGNZ      32
    GLOBAL_DATA(jconst_ycc_rgb_convert12_avx2)

EXTN(jconst_ycc_rgb_convert12_avx2):

PW_F0402_F0250   times 8 dw  F_0_402, 16384
PW_MF0344_F0285  times 8 dw -F_0_344, F_0_285
PW_MF0228        times 16 dw -F_0_228
PW_TWO           times 16 dw  2
PD_ONEHALF       times 8 dd  (1 << (SCALEBITS - 1))
PW_CENTERJ12SAMP times 16 dw  CENTERJ12SAMPLE
PW_MAXJ12SAMP    times 16 dw  MAXJ12SAMPLE
PW_ZERO          times 16 dw  0

; vpshufb indices for INTERLEAVE3 and INTERLEAVE4 (see jcolsamp12.inc)
PB_INT3_C0      times 2 db  0, 1, 6, 7, 12, 13, 2, 3, \
                            8, 9, 14, 15, 4, 5, 10, 11
PB_INT3_C1      times 2 db  10, 11, 0, 1, 6, 7, 12, 13, \
                            2, 3, 8, 9, 14, 15, 4, 5
PB_INT3_C2      times 2 db  4, 5, 10, 11, 0, 1, 6, 7, \
                            12, 13, 2, 3, 8, 9, 14, 15
PB_INT4         times 2 db  0, 1, 4, 5, 8, 9, 12, 13, \
                            2, 3, 6, 7, 10, 11, 14, 15

    ALIGNZ      32

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

%include "jdcolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_RGB_RED
%define RGB_GREEN  EXT_RGB_GREEN
%define RGB_BLUE  EXT_RGB_BLUE
%define RGB_PIXELSIZE  EXT_RGB_PIXELSIZE
%define jsimd12_ycc_rgb_convert_avx2  jsimd12_ycc_extrgb_convert_avx2
%include "jdcolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_RGBX_RED
%define RGB_GREEN  EXT_RGBX_GREEN
%define RGB_BLUE  EXT_RGBX_BLUE
%define RGB_PIXELSIZE  EXT_RGBX_PIXELSIZE
%define jsimd12_ycc_rgb_convert_avx2  jsimd12_ycc_extrgbx_convert_avx2
%include "jdcolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_BGR_RED
%define RGB_GREEN  EXT_BGR_GREEN
%define RGB_BLUE  EXT_BGR_BLUE
%define RGB_PIXELSIZE  EXT_BGR_PIXELSIZE
%define jsimd12_ycc_rgb_convert_avx2  jsimd12_ycc_extbgr_convert_avx2
%include "jdcolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_BGRX_RED
%define RGB_GREEN  EXT_BGRX_GREEN
%define RGB_BLUE  EXT_BGRX_BLUE
%define RGB_PIXELSIZE  EXT_BGRX_PIXELSIZE
%define jsimd12_ycc_rgb_convert_avx2  jsimd12_ycc_extbgrx_convert_avx2
%include "jdcolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_XBGR_RED
%define RGB_GREEN  EXT_XBGR_GREEN
%define RGB_BLUE  EXT_XBGR_BLUE
%define RGB_PIXELSIZE  EXT_XBGR_PIXELSIZE
%define jsimd12_ycc_rgb_convert_avx2  jsimd12_ycc_extxbgr_convert_avx2
%include "jdcolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_XRGB_RED
%define RGB_GREEN  EXT_XRGB_GREEN
%define RGB_BLUE  EXT_XRGB_BLUE
%define RGB_PIXELSIZE  EXT_XRGB_PIXELSIZE
%define jsimd12_ycc_rgb_convert_avx2  jsimd12_ycc_extxrgb_convert_avx2
%include "jdcolext12-avx2.asm"
