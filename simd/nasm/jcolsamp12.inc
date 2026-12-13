;
; jcolsamp12.inc - pixel layout macros for the 12-bit AVX2 color converters
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; 12-bit RGB pixels consist of 3 or 4 (RGB_PIXELSIZE) J12SAMPLEs (words).  The
; macros in this file convert 16 interleaved pixels into four YMM registers,
; ymm4-ymm7, which hold the 16 samples at offsets 0-3 within the pixels
; (channels 0-3), in pixel order.  ymmR, ymmG, and ymmB are defined as the
; channel registers that hold the red, green, and blue samples, according to
; RGB_RED, RGB_GREEN, and RGB_BLUE.  (This file is included once for each
; pixel format, so those aliases are redefined each time.)
;
; The module that includes this file must define the following constants in
; its constant table:
;
;   PB_DEINT3_C0, PB_DEINT3_C1, PB_DEINT3_C2, PB_DEINT4

%undef ymmR
%undef ymmG
%undef ymmB
%if RGB_RED == 0
%define ymmR  ymm4
%elif RGB_RED == 1
%define ymmR  ymm5
%elif RGB_RED == 2
%define ymmR  ymm6
%else
%define ymmR  ymm7
%endif
%if RGB_GREEN == 0
%define ymmG  ymm4
%elif RGB_GREEN == 1
%define ymmG  ymm5
%elif RGB_GREEN == 2
%define ymmG  ymm6
%else
%define ymmG  ymm7
%endif
%if RGB_BLUE == 0
%define ymmB  ymm4
%elif RGB_BLUE == 1
%define ymmB  ymm5
%elif RGB_BLUE == 2
%define ymmB  ymm6
%else
%define ymmB  ymm7
%endif

%ifndef JCOLSAMP12_MACROS_DEFINED
%define JCOLSAMP12_MACROS_DEFINED

; Deinterleave 16 pixels of 3 samples (48 words.)
;
; %1 = address of the pixels
; Out: ymm4-ymm6 = channels 0-2
; Uses ymm0-ymm2
;
; Pixels 0-7 are loaded into the low 128-bit lanes and pixels 8-15 into the
; high 128-bit lanes of ymm0-ymm2, so each lane contains the 24 words of 8
; pixels, in order, and the two lanes are processed identically.  Within a
; lane, word i (0-23) belongs to channel i % 3, so channel 0 occupies words
; {0, 3, 6} of ymm0, {1, 4, 7} of ymm1, and {2, 5} of ymm2 (counting the words
; of each register separately.)  Those positions do not overlap, so two
; vpblendw instructions gather the 8 channel-0 words of the lane into one
; register, and vpshufb puts them in pixel order.  The same is true of
; channels 1 and 2, with the roles of ymm0-ymm2 rotated.

%macro DEINTERLEAVE3 1
    vmovdqu     xmm0, XMMWORD [%1 + 0 * SIZEOF_XMMWORD]
    vinserti128 ymm0, ymm0, XMMWORD [%1 + 3 * SIZEOF_XMMWORD], 1
    vmovdqu     xmm1, XMMWORD [%1 + 1 * SIZEOF_XMMWORD]
    vinserti128 ymm1, ymm1, XMMWORD [%1 + 4 * SIZEOF_XMMWORD], 1
    vmovdqu     xmm2, XMMWORD [%1 + 2 * SIZEOF_XMMWORD]
    vinserti128 ymm2, ymm2, XMMWORD [%1 + 5 * SIZEOF_XMMWORD], 1

    vpblendw    ymm4, ymm0, ymm1, 0x92  ; (p0 p3 .. p1 p4 .. p2 p5)
    vpblendw    ymm4, ymm4, ymm2, 0x24  ; (p0 p3 p6 p1 p4 p7 p2 p5)
    vpshufb     ymm4, ymm4, [rel PB_DEINT3_C0]
    vpblendw    ymm5, ymm0, ymm1, 0x24  ; (.. p0 p3 .. p1 p4 .. p2)
    vpblendw    ymm5, ymm5, ymm2, 0x49  ; (p5 p0 p3 p6 p1 p4 p7 p2)
    vpshufb     ymm5, ymm5, [rel PB_DEINT3_C1]
    vpblendw    ymm6, ymm0, ymm1, 0x49  ; (p2 .. p0 p3 .. p1 p4 ..)
    vpblendw    ymm6, ymm6, ymm2, 0x92  ; (p2 p5 p0 p3 p6 p1 p4 p7)
    vpshufb     ymm6, ymm6, [rel PB_DEINT3_C2]
%endmacro

; Deinterleave 16 pixels of 4 samples (64 words.)
;
; %1 = address of the pixels
; Out: ymm4-ymm7 = channels 0-3
; Uses ymm0-ymm3
;
; Register ymm<i> (i = 0-3) is loaded with pixels 2i and 2i+1 in its low lane
; and pixels 2i+8 and 2i+9 in its high lane.  vpshufb groups the two samples
; of each channel within each lane into a dword, which gives a 4x4 matrix of
; dwords per lane (rows = registers, columns = channels), and transposing that
; matrix yields the channels, with pixels 0-7 in the low lanes and pixels 8-15
; in the high lanes.

%macro DEINTERLEAVE4 1
    vmovdqu     xmm0, XMMWORD [%1 + 0 * SIZEOF_XMMWORD]
    vinserti128 ymm0, ymm0, XMMWORD [%1 + 4 * SIZEOF_XMMWORD], 1
    vmovdqu     xmm1, XMMWORD [%1 + 1 * SIZEOF_XMMWORD]
    vinserti128 ymm1, ymm1, XMMWORD [%1 + 5 * SIZEOF_XMMWORD], 1
    vmovdqu     xmm2, XMMWORD [%1 + 2 * SIZEOF_XMMWORD]
    vinserti128 ymm2, ymm2, XMMWORD [%1 + 6 * SIZEOF_XMMWORD], 1
    vmovdqu     xmm3, XMMWORD [%1 + 3 * SIZEOF_XMMWORD]
    vinserti128 ymm3, ymm3, XMMWORD [%1 + 7 * SIZEOF_XMMWORD], 1

    vpshufb     ymm0, ymm0, [rel PB_DEINT4]  ; (c0 c1 c2 c3 | c0 c1 c2 c3)
    vpshufb     ymm1, ymm1, [rel PB_DEINT4]  ; (each dword = 2 pixels)
    vpshufb     ymm2, ymm2, [rel PB_DEINT4]
    vpshufb     ymm3, ymm3, [rel PB_DEINT4]

    vpunpckldq  ymm4, ymm0, ymm1        ; (0c0 1c0 0c1 1c1 | ...)
    vpunpckhdq  ymm1, ymm0, ymm1        ; (0c2 1c2 0c3 1c3 | ...)
    vpunpckldq  ymm6, ymm2, ymm3        ; (2c0 3c0 2c1 3c1 | ...)
    vpunpckhdq  ymm3, ymm2, ymm3        ; (2c2 3c2 2c3 3c3 | ...)
    vpunpckhqdq ymm5, ymm4, ymm6        ; channel 1
    vpunpcklqdq ymm4, ymm4, ymm6        ; channel 0
    vpunpcklqdq ymm6, ymm1, ymm3        ; channel 2
    vpunpckhqdq ymm7, ymm1, ymm3        ; channel 3
%endmacro

%endif  ; JCOLSAMP12_MACROS_DEFINED
