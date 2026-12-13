;
; jcolsamp12.inc - pixel layout macros for the 12-bit AVX2 color converters
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; 12-bit RGB pixels consist of 3 or 4 (RGB_PIXELSIZE) J12SAMPLEs (words).  The
; macros in this file convert between 16 interleaved pixels and four YMM
; registers, ymm4-ymm7, which hold the 16 samples at offsets 0-3 within the
; pixels (channels 0-3), in pixel order.  ymmR, ymmG, and ymmB are defined as
; the channel registers that hold the red, green, and blue samples, according
; to RGB_RED, RGB_GREEN, and RGB_BLUE, and with 4-sample pixels, ymmX is
; defined as the remaining channel register.  (This file is included once for
; each pixel format, so those aliases are redefined each time.)
;
; A module that uses DEINTERLEAVE3/DEINTERLEAVE4 must define the following
; constants in its constant table:
;
;   PB_DEINT3_C0, PB_DEINT3_C1, PB_DEINT3_C2, PB_DEINT4
;
; A module that uses INTERLEAVE3/INTERLEAVE4 must define the following
; constants in its constant table:
;
;   PB_INT3_C0, PB_INT3_C1, PB_INT3_C2, PB_INT4

%undef ymmR
%undef ymmG
%undef ymmB
%undef ymmX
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

%if RGB_PIXELSIZE == 4
%if RGB_RED + RGB_GREEN + RGB_BLUE == 6
%define ymmX  ymm4
%elif RGB_RED + RGB_GREEN + RGB_BLUE == 5
%define ymmX  ymm5
%elif RGB_RED + RGB_GREEN + RGB_BLUE == 4
%define ymmX  ymm6
%else
%define ymmX  ymm7
%endif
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

; Interleave 16 pixels of 3 samples (48 words.)  This is the inverse of
; DEINTERLEAVE3.
;
; In: ymm4-ymm6 = channels 0-2
; %1 = address of the pixels
; Uses ymm0-ymm3, ymm4-ymm6 (modified)
;
; vpshufb puts the 8 samples of each channel within each lane in the order in
; which DEINTERLEAVE3 gathers them, so that they are at the positions that
; they occupy in the words of the pixels, and vpblendw combines them.

%macro INTERLEAVE3 1
    vpshufb     ymm4, ymm4, [rel PB_INT3_C0]  ; (p0 p3 p6 p1 p4 p7 p2 p5)
    vpshufb     ymm5, ymm5, [rel PB_INT3_C1]  ; (p5 p0 p3 p6 p1 p4 p7 p2)
    vpshufb     ymm6, ymm6, [rel PB_INT3_C2]  ; (p2 p5 p0 p3 p6 p1 p4 p7)

    vpblendw    ymm0, ymm4, ymm5, 0x92
    vpblendw    ymm0, ymm0, ymm6, 0x24  ; words 0-7 of each lane
    vpblendw    ymm1, ymm4, ymm5, 0x24
    vpblendw    ymm1, ymm1, ymm6, 0x49  ; words 8-15 of each lane
    vpblendw    ymm2, ymm4, ymm5, 0x49
    vpblendw    ymm2, ymm2, ymm6, 0x92  ; words 16-23 of each lane

    vperm2i128  ymm3, ymm0, ymm1, 0x20  ; words 0-15 of the pixels
    vperm2i128  ymm0, ymm2, ymm0, 0x30  ; words 16-31
    vperm2i128  ymm1, ymm1, ymm2, 0x31  ; words 32-47
    vmovdqu     YMMWORD [%1 + 0 * SIZEOF_YMMWORD], ymm3
    vmovdqu     YMMWORD [%1 + 1 * SIZEOF_YMMWORD], ymm0
    vmovdqu     YMMWORD [%1 + 2 * SIZEOF_YMMWORD], ymm1
%endmacro

; Interleave 16 pixels of 4 samples (64 words.)  This is the inverse of
; DEINTERLEAVE4.
;
; In: ymm4-ymm7 = channels 0-3
; %1 = address of the pixels
; Uses ymm0-ymm3, ymm4 (modified)

%macro INTERLEAVE4 1
    vpunpckldq  ymm0, ymm4, ymm5        ; (p01c0 p01c1 p23c0 p23c1 | ...)
    vpunpckhdq  ymm1, ymm4, ymm5        ; (p45c0 p45c1 p67c0 p67c1 | ...)
    vpunpckldq  ymm2, ymm6, ymm7        ; (p01c2 p01c3 p23c2 p23c3 | ...)
    vpunpckhdq  ymm3, ymm6, ymm7        ; (p45c2 p45c3 p67c2 p67c3 | ...)
    vpunpckhqdq ymm4, ymm0, ymm2        ; pixels 2-3 | 10-11
    vpunpcklqdq ymm0, ymm0, ymm2        ; pixels 0-1 | 8-9
    vpunpcklqdq ymm2, ymm1, ymm3        ; pixels 4-5 | 12-13
    vpunpckhqdq ymm1, ymm1, ymm3        ; pixels 6-7 | 14-15

    vpshufb     ymm0, ymm0, [rel PB_INT4]
    vpshufb     ymm4, ymm4, [rel PB_INT4]
    vpshufb     ymm2, ymm2, [rel PB_INT4]
    vpshufb     ymm1, ymm1, [rel PB_INT4]

    vperm2i128  ymm3, ymm0, ymm4, 0x20  ; pixels 0-3
    vperm2i128  ymm0, ymm0, ymm4, 0x31  ; pixels 8-11
    vperm2i128  ymm4, ymm2, ymm1, 0x20  ; pixels 4-7
    vperm2i128  ymm2, ymm2, ymm1, 0x31  ; pixels 12-15
    vmovdqu     YMMWORD [%1 + 0 * SIZEOF_YMMWORD], ymm3
    vmovdqu     YMMWORD [%1 + 1 * SIZEOF_YMMWORD], ymm4
    vmovdqu     YMMWORD [%1 + 2 * SIZEOF_YMMWORD], ymm0
    vmovdqu     YMMWORD [%1 + 3 * SIZEOF_YMMWORD], ymm2
%endmacro

%endif  ; JCOLSAMP12_MACROS_DEFINED
