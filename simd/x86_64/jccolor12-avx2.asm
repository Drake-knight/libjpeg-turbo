;
; RGB-to-YCbCr Color Conversion for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; This file implements the same algorithm as the 12-bit instance of
; rgb_ycc_convert() in jccolext.c, for each RGB pixel format.  The C
; implementation sums three entries of a table of scaled products (see
; rgb_ycc_start() in jccolor.c), and this implementation computes the same
; integer sums arithmetically, so the output is identical for every input.

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------

%define SCALEBITS  16

F_0_081 equ  5329                ; FIX(0.08131)
F_0_114 equ  7471                ; FIX(0.11400)
F_0_168 equ 11059                ; FIX(0.16874)
F_0_299 equ 19595                ; FIX(0.29900)
F_0_331 equ 21709                ; FIX(0.33126)
F_0_418 equ 27439                ; FIX(0.41869)
F_0_587 equ 38470                ; FIX(0.58700)
F_0_293 equ (F_0_587 / 2)        ; FIX(0.58700) / 2 (exact)

; --------------------------------------------------------------------------
    SECTION     SEG_CONST

    ALIGNZ      32
    GLOBAL_DATA(jconst_rgb_ycc_convert12_avx2)

EXTN(jconst_rgb_ycc_convert12_avx2):

PW_F0299_F0293  times 8 dw  F_0_299,  F_0_293
PW_F0114_F0293  times 8 dw  F_0_114,  F_0_293
PW_MF016_MF033  times 8 dw -F_0_168, -F_0_331
PW_MF008_MF041  times 8 dw -F_0_081, -F_0_418
PD_ONEHALFM1_CJ times 8 dd  (1 << (SCALEBITS - 1)) - 1 + \
                            (CENTERJ12SAMPLE << SCALEBITS)
PD_ONEHALF      times 8 dd  (1 << (SCALEBITS - 1))
PW_MAXJ12SAMP   times 16 dw  MAXJ12SAMPLE

; vpshufb indices for DEINTERLEAVE3 and DEINTERLEAVE4 (see jcolsamp12.inc)
PB_DEINT3_C0    times 2 db  0, 1, 6, 7, 12, 13, 2, 3, \
                            8, 9, 14, 15, 4, 5, 10, 11
PB_DEINT3_C1    times 2 db  2, 3, 8, 9, 14, 15, 4, 5, \
                            10, 11, 0, 1, 6, 7, 12, 13
PB_DEINT3_C2    times 2 db  4, 5, 10, 11, 0, 1, 6, 7, \
                            12, 13, 2, 3, 8, 9, 14, 15
PB_DEINT4       times 2 db  0, 1, 8, 9, 2, 3, 10, 11, \
                            4, 5, 12, 13, 6, 7, 14, 15

    ALIGNZ      32

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

%include "jccolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_RGB_RED
%define RGB_GREEN  EXT_RGB_GREEN
%define RGB_BLUE  EXT_RGB_BLUE
%define RGB_PIXELSIZE  EXT_RGB_PIXELSIZE
%define jsimd12_rgb_ycc_convert_avx2  jsimd12_extrgb_ycc_convert_avx2
%include "jccolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_RGBX_RED
%define RGB_GREEN  EXT_RGBX_GREEN
%define RGB_BLUE  EXT_RGBX_BLUE
%define RGB_PIXELSIZE  EXT_RGBX_PIXELSIZE
%define jsimd12_rgb_ycc_convert_avx2  jsimd12_extrgbx_ycc_convert_avx2
%include "jccolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_BGR_RED
%define RGB_GREEN  EXT_BGR_GREEN
%define RGB_BLUE  EXT_BGR_BLUE
%define RGB_PIXELSIZE  EXT_BGR_PIXELSIZE
%define jsimd12_rgb_ycc_convert_avx2  jsimd12_extbgr_ycc_convert_avx2
%include "jccolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_BGRX_RED
%define RGB_GREEN  EXT_BGRX_GREEN
%define RGB_BLUE  EXT_BGRX_BLUE
%define RGB_PIXELSIZE  EXT_BGRX_PIXELSIZE
%define jsimd12_rgb_ycc_convert_avx2  jsimd12_extbgrx_ycc_convert_avx2
%include "jccolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_XBGR_RED
%define RGB_GREEN  EXT_XBGR_GREEN
%define RGB_BLUE  EXT_XBGR_BLUE
%define RGB_PIXELSIZE  EXT_XBGR_PIXELSIZE
%define jsimd12_rgb_ycc_convert_avx2  jsimd12_extxbgr_ycc_convert_avx2
%include "jccolext12-avx2.asm"

%undef RGB_RED
%undef RGB_GREEN
%undef RGB_BLUE
%undef RGB_PIXELSIZE
%define RGB_RED  EXT_XRGB_RED
%define RGB_GREEN  EXT_XRGB_GREEN
%define RGB_BLUE  EXT_XRGB_BLUE
%define RGB_PIXELSIZE  EXT_XRGB_PIXELSIZE
%define jsimd12_rgb_ycc_convert_avx2  jsimd12_extxrgb_ycc_convert_avx2
%include "jccolext12-avx2.asm"
