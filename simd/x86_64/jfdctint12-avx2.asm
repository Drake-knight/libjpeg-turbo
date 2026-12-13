;
; Accurate Integer Forward DCT for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; This file implements the same algorithm as jpeg12_fdct_islow() (the 12-bit
; instance of _jpeg_fdct_islow() in jfdctint.c), using 32-bit integer lanes.
; The C implementation uses JLONG (long) intermediate values, which are 64-bit
; on most x86-64 platforms, so this implementation is exact only under the
; following conditions:
;
; - Inputs:  the only producer of the DCT input is convsamp() in jcdctmgr.c,
;   which stores a J12SAMPLE (short) minus CENTERJ12SAMPLE in each element, so
;   every input x is in the range [-34816, 30719].  (The samples are in the
;   range [0, 4095] unless they were not range-limited, for instance with
;   JCS_YCbCr or JCS_GRAYSCALE input and no color conversion.)  Thus, when
;   DCTELEM is 8 bytes, only the low dword of each input is loaded.
;
; - Pass 1 (rows):  Before the final descaling, each output of pass 1 is a
;   linear combination of the eight inputs in a row with integer weights.  The
;   largest sum of the absolute values of those weights is 60548, so every
;   value before the final descaling (including the rounding term added by
;   DESCALE()) is at most 60548 * 34816 + 2048 = 2108041216 < 2^31.  Pass 1
;   uses only additions, subtractions, multiplications, and left shifts before
;   the final descaling, so computing it modulo 2^32 (using wrapping 32-bit
;   arithmetic) and then descaling yields the exact result for every input.
;
; - Pass 2 (columns):  The same is true of pass 2 if every value before the
;   final descaling is less than 2^31 in magnitude.  If every |x| in the block
;   is <= T, then the magnitude of pass-1 output 0 or 4 is at most 16 * T, and
;   the magnitude of any other pass-1 output u is at most
;   (S(u) * T + 2048) >> 12, where S(u) is the sum of the absolute values of
;   its weights.  The largest value in pass 2 before the final descaling is
;   then 60548 * 16 * T + 8192 (output 6 or 2 of a column of pass-1 outputs
;   0), which is less than 2^31 if and only if T <= 2216.  (That bound is
;   attained:  with T = 2217, the block in which x = 2217 or -2217, matching
;   the signs of the weights, yields 2147766848.)  This implementation checks
;   that every |x| in the block is <= 2216, and if not, it returns 0 without
;   storing anything, and the caller must use the C implementation.  The
;   inputs of blocks containing only samples in the range [0, 4095] are in the
;   range [-2048, 2047], so only blocks containing samples that were not
;   range-limited can be declined.
;
; When DCTELEM is 4 bytes (Win64, x32), the C implementation also uses 32-bit
; intermediate values.  Some of them can exceed the range of a 32-bit integer
; even if all samples are in the range [0, 4095] (for instance, z5 in pass 2
; with a block whose top half is 4095 and whose bottom half is 0), which is
; signed integer overflow in C, but the final values fit, so the C
; implementation produces the exact result if its 32-bit arithmetic wraps, as
; this implementation's does.  Blocks that this implementation declines are
; processed by the C implementation itself.
;
; Using 32-bit lanes throughout, together with the per-block range check, is a
; deliberate design decision, not an interim step.  The output of this
; implementation (or of the C implementation that the caller uses when a
; block is declined) is identical to that of jpeg12_fdct_islow() for every
; input (when DCTELEM is 4 bytes, given wrapping 32-bit arithmetic in the C
; implementation, as described above.)

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------

%define CONST_BITS  13
%define PASS1_BITS  1

%define DESCALE_P1  (CONST_BITS - PASS1_BITS)
%define DESCALE_P2  (CONST_BITS + PASS1_BITS)

F_0_298 equ  2446               ; FIX(0.298631336)
F_0_390 equ  3196               ; FIX(0.390180644)
F_0_541 equ  4433               ; FIX(0.541196100)
F_0_765 equ  6270               ; FIX(0.765366865)
F_0_899 equ  7373               ; FIX(0.899976223)
F_1_175 equ  9633               ; FIX(1.175875602)
F_1_501 equ 12299               ; FIX(1.501321110)
F_1_847 equ 15137               ; FIX(1.847759065)
F_1_961 equ 16069               ; FIX(1.961570560)
F_2_053 equ 16819               ; FIX(2.053119869)
F_2_562 equ 20995               ; FIX(2.562915447)
F_3_072 equ 25172               ; FIX(3.072711026)

; --------------------------------------------------------------------------
    SECTION     SEG_CONST

    ALIGNZ      32
    GLOBAL_DATA(jconst_fdct_islow12_avx2)

EXTN(jconst_fdct_islow12_avx2):

; The SIMD dispatcher checks the first element of this table against
; sizeof(DCTELEM), so PD_SIZEOF_DCTELEM must remain first.  (The value is
; repeated 8 times so that the entries that follow it remain 32-byte-aligned,
; for performance only.  This implementation does not use any instructions
; that require aligned memory operands.)
PD_SIZEOF_DCTELEM  times 8 dd  SIZEOF_DCTELEM12
PD_F0541           times 8 dd  F_0_541
PD_F0765           times 8 dd  F_0_765
PD_MF1847          times 8 dd -F_1_847
PD_F1175           times 8 dd  F_1_175
PD_F0298           times 8 dd  F_0_298
PD_F2053           times 8 dd  F_2_053
PD_F3072           times 8 dd  F_3_072
PD_F1501           times 8 dd  F_1_501
PD_MF0899          times 8 dd -F_0_899
PD_MF2562          times 8 dd -F_2_562
PD_MF1961          times 8 dd -F_1_961
PD_MF0390          times 8 dd -F_0_390
PD_DESCALE_P1      times 8 dd  1 << (DESCALE_P1 - 1)
PD_DESCALE_P2      times 8 dd  1 << (DESCALE_P2 - 1)
PD_ONE             times 8 dd  1
PD_MAXINPUT        times 8 dd  2216

    ALIGNZ      32

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

; Transpose an 8x8 matrix of dwords
;
; In: ymm0-ymm7 = rows 0-7
; Out: ymm0-ymm7 = columns 0-7
; Uses ymm8-ymm15
; %1 = 0 if the dwords in each input row are in order, or 1 if they are in the
;      order (0 1 4 5 | 2 3 6 7)

%macro TRANSPOSE8X8D 1
    vpunpckldq  ymm8, ymm0, ymm1        ; (00 10 01 11 | 04 14 05 15)
    vpunpckhdq  ymm9, ymm0, ymm1        ; (02 12 03 13 | 06 16 07 17)
    vpunpckldq  ymm10, ymm2, ymm3
    vpunpckhdq  ymm11, ymm2, ymm3
    vpunpckldq  ymm12, ymm4, ymm5
    vpunpckhdq  ymm13, ymm4, ymm5
    vpunpckldq  ymm14, ymm6, ymm7
    vpunpckhdq  ymm15, ymm6, ymm7

    vpunpcklqdq ymm0, ymm8, ymm10       ; (00 10 20 30 | 04 14 24 34)
    vpunpckhqdq ymm1, ymm8, ymm10       ; (01 11 21 31 | 05 15 25 35)
    vpunpcklqdq ymm2, ymm9, ymm11       ; (02 12 22 32 | 06 16 26 36)
    vpunpckhqdq ymm3, ymm9, ymm11       ; (03 13 23 33 | 07 17 27 37)
    vpunpcklqdq ymm4, ymm12, ymm14      ; (40 50 60 70 | 44 54 64 74)
    vpunpckhqdq ymm5, ymm12, ymm14
    vpunpcklqdq ymm6, ymm13, ymm15
    vpunpckhqdq ymm7, ymm13, ymm15

    ; ymm<8 + p> = the dwords in position p of each input row
    vperm2i128  ymm8, ymm0, ymm4, 0x20
    vperm2i128  ymm12, ymm0, ymm4, 0x31
    vperm2i128  ymm9, ymm1, ymm5, 0x20
    vperm2i128  ymm13, ymm1, ymm5, 0x31
    vperm2i128  ymm10, ymm2, ymm6, 0x20
    vperm2i128  ymm14, ymm2, ymm6, 0x31
    vperm2i128  ymm11, ymm3, ymm7, 0x20
    vperm2i128  ymm15, ymm3, ymm7, 0x31

    vmovdqa     ymm0, ymm8              ; column 0
    vmovdqa     ymm1, ymm9              ; column 1
%if %1 == 0
    vmovdqa     ymm2, ymm10             ; column 2
    vmovdqa     ymm3, ymm11             ; column 3
    vmovdqa     ymm4, ymm12             ; column 4
    vmovdqa     ymm5, ymm13             ; column 5
%else
    vmovdqa     ymm2, ymm12             ; column 2 (position 4)
    vmovdqa     ymm3, ymm13             ; column 3 (position 5)
    vmovdqa     ymm4, ymm10             ; column 4 (position 2)
    vmovdqa     ymm5, ymm11             ; column 5 (position 3)
%endif
    vmovdqa     ymm6, ymm14             ; column 6
    vmovdqa     ymm7, ymm15             ; column 7
%endmacro

; One pass of the 1-D FDCT on 8 vectors of 8 dwords, using the same steps as
; jfdctint.c.  The DCT is performed across the eight registers, so each dword
; lane is an independent 1-D FDCT.
;
; In: ymm0-ymm7 = inputs 0-7
; Out: ymm0-ymm7 = outputs 0-7 (descaled)
; Uses ymm8-ymm15
; %1 = pass (1 or 2)

%macro DODCT 1
    vpaddd      ymm8, ymm0, ymm7                ; ymm8 = tmp0
    vpsubd      ymm15, ymm0, ymm7               ; ymm15 = tmp7
    vpaddd      ymm9, ymm1, ymm6                ; ymm9 = tmp1
    vpsubd      ymm14, ymm1, ymm6               ; ymm14 = tmp6
    vpaddd      ymm10, ymm2, ymm5               ; ymm10 = tmp2
    vpsubd      ymm13, ymm2, ymm5               ; ymm13 = tmp5
    vpaddd      ymm11, ymm3, ymm4               ; ymm11 = tmp3
    vpsubd      ymm12, ymm3, ymm4               ; ymm12 = tmp4

    ; Even part

    vpaddd      ymm0, ymm8, ymm11               ; ymm0 = tmp10
    vpsubd      ymm1, ymm8, ymm11               ; ymm1 = tmp13
    vpaddd      ymm2, ymm9, ymm10               ; ymm2 = tmp11
    vpsubd      ymm3, ymm9, ymm10               ; ymm3 = tmp12

    vpsubd      ymm4, ymm0, ymm2                ; ymm4 = tmp10 - tmp11
    vpaddd      ymm0, ymm0, ymm2                ; ymm0 = tmp10 + tmp11

    vpaddd      ymm8, ymm3, ymm1
    vpmulld     ymm8, ymm8, [rel PD_F0541]      ; ymm8 = z1
    vpmulld     ymm9, ymm1, [rel PD_F0765]
    vpaddd      ymm2, ymm8, ymm9                ; ymm2 = out2 (undescaled)
    vpmulld     ymm10, ymm3, [rel PD_MF1847]
    vpaddd      ymm6, ymm8, ymm10               ; ymm6 = out6 (undescaled)

    ; Odd part

    vpaddd      ymm1, ymm12, ymm15              ; ymm1 = z1
    vpaddd      ymm3, ymm13, ymm14              ; ymm3 = z2
    vpaddd      ymm5, ymm12, ymm14              ; ymm5 = z3
    vpaddd      ymm7, ymm13, ymm15              ; ymm7 = z4
    vpaddd      ymm8, ymm5, ymm7
    vpmulld     ymm8, ymm8, [rel PD_F1175]      ; ymm8 = z5

    vpmulld     ymm12, ymm12, [rel PD_F0298]    ; ymm12 = tmp4
    vpmulld     ymm13, ymm13, [rel PD_F2053]    ; ymm13 = tmp5
    vpmulld     ymm14, ymm14, [rel PD_F3072]    ; ymm14 = tmp6
    vpmulld     ymm15, ymm15, [rel PD_F1501]    ; ymm15 = tmp7
    vpmulld     ymm1, ymm1, [rel PD_MF0899]     ; ymm1 = z1
    vpmulld     ymm3, ymm3, [rel PD_MF2562]     ; ymm3 = z2
    vpmulld     ymm5, ymm5, [rel PD_MF1961]     ; ymm5 = z3
    vpmulld     ymm7, ymm7, [rel PD_MF0390]     ; ymm7 = z4

    vpaddd      ymm5, ymm5, ymm8                ; z3 += z5
    vpaddd      ymm7, ymm7, ymm8                ; z4 += z5

    vpaddd      ymm12, ymm12, ymm1
    vpaddd      ymm12, ymm12, ymm5              ; ymm12 = out7 (undescaled)
    vpaddd      ymm13, ymm13, ymm3
    vpaddd      ymm13, ymm13, ymm7              ; ymm13 = out5 (undescaled)
    vpaddd      ymm14, ymm14, ymm3
    vpaddd      ymm14, ymm14, ymm5              ; ymm14 = out3 (undescaled)
    vpaddd      ymm15, ymm15, ymm1
    vpaddd      ymm15, ymm15, ymm7              ; ymm15 = out1 (undescaled)

    ; Descaling

%if %1 == 1
    vpslld      ymm0, ymm0, PASS1_BITS
    vpslld      ymm4, ymm4, PASS1_BITS
%else
    vpaddd      ymm0, ymm0, [rel PD_ONE]
    vpsrad      ymm0, ymm0, PASS1_BITS
    vpaddd      ymm4, ymm4, [rel PD_ONE]
    vpsrad      ymm4, ymm4, PASS1_BITS
%endif
    DESCALE     %1, ymm2, ymm2
    DESCALE     %1, ymm6, ymm6
    DESCALE     %1, ymm1, ymm15
    DESCALE     %1, ymm3, ymm14
    DESCALE     %1, ymm5, ymm13
    DESCALE     %1, ymm7, ymm12
%endmacro

; %1 = pass, %2 = destination, %3 = source
;
; Pass 1:  %2 = (%3 + 2^11) >> 12
; Pass 2:  %2 = (%3 + 2^13) >> 14

%macro DESCALE 3
%if %1 == 1
    vpaddd      %2, %3, [rel PD_DESCALE_P1]
    vpsrad      %2, %2, DESCALE_P1
%else
    vpaddd      %2, %3, [rel PD_DESCALE_P2]
    vpsrad      %2, %2, DESCALE_P2
%endif
%endmacro

; --------------------------------------------------------------------------
;
; Perform the forward DCT on one block of samples, in place.
;
; GLOBAL(int)
; jsimd12_fdct_islow_avx2(DCTELEM *data)
;
; Returns 1 if the block was processed, or 0 (without storing anything) if an
; input is out of range (see above.)
;
; r10 = DCTELEM *data

    align       32
    GLOBAL_FUNCTION(jsimd12_fdct_islow_avx2)

EXTN(jsimd12_fdct_islow_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    PUSH_XMM    8
    COLLECT_ARGS 1

    ; -- Load:  ymm<r> = row r (32-bit)

%if SIZEOF_DCTELEM12 == 8
    ; The low dwords of the 8 elements of row r are gathered in the order
    ; (0 1 4 5 | 2 3 6 7).
%assign r 0
%rep 8
    vmovdqu     ymm8, YMMWORD [r10 + (r * DCTSIZE + 0) * SIZEOF_DCTELEM12]
    vshufps     ymm %+ r, ymm8, \
                YMMWORD [r10 + (r * DCTSIZE + 4) * SIZEOF_DCTELEM12], 0x88
%assign r r + 1
%endrep
%else
%assign r 0
%rep 8
    vmovdqu     ymm %+ r, YMMWORD [r10 + r * DCTSIZE * SIZEOF_DCTELEM12]
%assign r r + 1
%endrep
%endif

    ; -- Range check:  max |x| <= 2216?

    vpabsd      ymm8, ymm0
    vpabsd      ymm9, ymm1
    vpmaxsd     ymm8, ymm8, ymm9
    vpabsd      ymm9, ymm2
    vpmaxsd     ymm8, ymm8, ymm9
    vpabsd      ymm9, ymm3
    vpmaxsd     ymm8, ymm8, ymm9
    vpabsd      ymm9, ymm4
    vpmaxsd     ymm8, ymm8, ymm9
    vpabsd      ymm9, ymm5
    vpmaxsd     ymm8, ymm8, ymm9
    vpabsd      ymm9, ymm6
    vpmaxsd     ymm8, ymm8, ymm9
    vpabsd      ymm9, ymm7
    vpmaxsd     ymm8, ymm8, ymm9
    vpcmpgtd    ymm8, ymm8, [rel PD_MAXINPUT]
    vptest      ymm8, ymm8
    jnz         near .outofrange

    ; -- Pass 1:  process rows

%if SIZEOF_DCTELEM12 == 8
    TRANSPOSE8X8D 1
%else
    TRANSPOSE8X8D 0
%endif
    DODCT       1

    ; -- Pass 2:  process columns

    TRANSPOSE8X8D 0
    DODCT       2                       ; ymm0-ymm7 = output rows 0-7

    ; -- Store

%if SIZEOF_DCTELEM12 == 8
%assign r 0
%rep 8
    vextracti128 xmm9, ymm %+ r, 1
    vpmovsxdq   ymm8, xmm %+ r
    vpmovsxdq   ymm9, xmm9
    vmovdqu     YMMWORD [r10 + (r * DCTSIZE + 0) * SIZEOF_DCTELEM12], ymm8
    vmovdqu     YMMWORD [r10 + (r * DCTSIZE + 4) * SIZEOF_DCTELEM12], ymm9
%assign r r + 1
%endrep
%else
%assign r 0
%rep 8
    vmovdqu     YMMWORD [r10 + r * DCTSIZE * SIZEOF_DCTELEM12], ymm %+ r
%assign r r + 1
%endrep
%endif

    mov         eax, 1
    jmp         short .return

.outofrange:
    xor         eax, eax

.return:
    vzeroupper
    UNCOLLECT_ARGS 1
    POP_XMM     8
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
