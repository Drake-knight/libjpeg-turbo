;
; Accurate Integer Inverse DCT for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; This file implements the same algorithm as jpeg12_idct_islow() (the 12-bit
; instance of _jpeg_idct_islow() in jidctint.c), using 32-bit integer lanes.
; The C implementation uses JLONG (long) intermediate values, which are 64-bit
; on most x86-64 platforms, so this implementation is exact only under the
; following conditions:
;
; - Dequantization:  the dequantized coefficient d = coef * quantval, with
;   |coef| <= 32768 and quantval <= 65535, satisfies |d| <= 2147450880, so it
;   is always exact in 32 bits.
;
; - Pass 1 (columns):  The largest sum of the absolute values of the integer
;   weights that any intermediate value in pass 1 applies to the eight
;   dequantized coefficients of a column is 61214.  Thus, if every |d| is
;   <= 32767, then every intermediate value in pass 1 (including the rounding
;   term added by DESCALE()) is less than 61214 * 32767 + 2048 < 2^31, and
;   pass 1 is exact in 32 bits.  This implementation checks that condition
;   first, and if any |d| in the block is greater than 32767, then it returns 0
;   without storing anything, and the caller must use the C implementation.
;   Blocks in 12-bit JPEG images that libjpeg-turbo compresses from samples in
;   the range [0, 4095] using quantization values <= 32767 (the limit enforced
;   by jpeg_add_quant_table()) are never declined, with any forward DCT method:
;   if |coef| <= 1, then |d| <= quantval <= 32767, and the quantizer's rounding
;   yields |coef| >= 2 only if the divisor is small enough relative to the DCT
;   output that |d| is well below 32767.  (|d| can exceed 16384, for instance
;   16387 for the DC coefficient of a block of 0s with quantval = 7.)  Thus,
;   blocks are declined only in corrupt or specially-crafted JPEG images and
;   in JPEG images compressed from samples that were not range-limited or
;   using quantization values > 32767.
;
; - Pass 2 (rows):  the C implementation stores
;   range_limit[(int)DESCALE(x, 17) & RANGE_MASK], where RANGE_MASK = 16383.
;   That depends only on bits 17-30 of x + 2^16, and those bits are unaffected
;   by computing x modulo 2^32 using wrapping 32-bit additions, subtractions,
;   multiplications, and left shifts.  Thus, pass 2 does not require a range
;   check.  Furthermore, for any index i, the 12-bit post-IDCT range limit
;   table yields range_limit[i & RANGE_MASK] == min(max(s + 2048, 0), 4095),
;   where s is the sign-extended 14-bit value of i & RANGE_MASK (see
;   prepare_range_limit_table() in jdmaster.c), so the range limiting is
;   computed arithmetically.
;
; - The C implementation has shortcuts for columns and rows in which all AC
;   terms are zero.  Those shortcuts produce the same results as the full
;   computation:  in pass 1, ((d << 13) + 2^11) >> 12 == d << 1, and in pass 2,
;   ((w << 13) + 2^16) >> 17 == (w + 8) >> 4.  Thus, this implementation always
;   performs the full computation.
;
; The 12-bit SIMD dispatcher does not use this implementation when
; decompressing an 8-bit-per-sample JPEG image with 12-bit-per-sample output,
; in which case the C implementation multiplies the coefficients by 16.
;
; Using 32-bit lanes throughout, together with the per-block range check, is a
; deliberate design decision, not an interim step.  The range check accounts
; for approximately 11% of the time spent per block (measured on an Intel Core
; i5-12500H), and in exchange, the output of this implementation (or of the C
; implementation that the caller uses when a block is declined) is identical
; to that of jpeg12_idct_islow() for every input, including corrupt or
; specially-crafted JPEG images.

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------

%define CONST_BITS  13
%define PASS1_BITS  1

; Address of row %1 of an 8x8 block of elements of size %3, starting at %2
%define BLKROW(n, b, s)  ((b) + (n) * DCTSIZE * (s))

%define DESCALE_P1  (CONST_BITS - PASS1_BITS)
%define DESCALE_P2  (CONST_BITS + PASS1_BITS + 3)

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
    GLOBAL_DATA(jconst_idct_islow12_avx2)

EXTN(jconst_idct_islow12_avx2):

; The SIMD dispatcher checks the first element of this table against
; sizeof(ISLOW_MULT_TYPE), so PD_SIZEOF_MULT must remain first.  (The value is
; repeated 8 times so that the entries that follow it remain 32-byte-aligned,
; for performance only.  This implementation does not use any instructions
; that require aligned memory operands.)
PD_SIZEOF_MULT    times 8 dd  SIZEOF_ISLOW_MULT_TYPE12
PD_F0541          times 8 dd  F_0_541
PD_MF1847         times 8 dd -F_1_847
PD_F0765          times 8 dd  F_0_765
PD_F1175          times 8 dd  F_1_175
PD_F0298          times 8 dd  F_0_298
PD_F2053          times 8 dd  F_2_053
PD_F3072          times 8 dd  F_3_072
PD_F1501          times 8 dd  F_1_501
PD_MF0899         times 8 dd -F_0_899
PD_MF2562         times 8 dd -F_2_562
PD_MF1961         times 8 dd -F_1_961
PD_MF0390         times 8 dd -F_0_390
PD_DESCALE_P1     times 8 dd  1 << (DESCALE_P1 - 1)
PD_DESCALE_P2     times 8 dd  1 << (DESCALE_P2 - 1)
PD_CENTERJ12SAMP  times 8 dd  2048
PD_MAXJ12SAMP     times 8 dd  4095
PD_ZERO           times 8 dd  0
PD_MAXDEQUANT     times 8 dd  32767

    ALIGNZ      32

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

; Transpose an 8x8 matrix of dwords
;
; In: ymm0-ymm7 = rows 0-7
; Out: ymm0-ymm7 = columns 0-7
; Uses ymm8-ymm15

%macro TRANSPOSE8X8D 0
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

    vperm2i128  ymm8, ymm0, ymm4, 0x20  ; column 0
    vperm2i128  ymm12, ymm0, ymm4, 0x31 ; column 4
    vperm2i128  ymm9, ymm1, ymm5, 0x20  ; column 1
    vperm2i128  ymm13, ymm1, ymm5, 0x31 ; column 5
    vperm2i128  ymm10, ymm2, ymm6, 0x20 ; column 2
    vperm2i128  ymm14, ymm2, ymm6, 0x31 ; column 6
    vperm2i128  ymm11, ymm3, ymm7, 0x20 ; column 3
    vperm2i128  ymm15, ymm3, ymm7, 0x31 ; column 7

    vmovdqa     ymm0, ymm8
    vmovdqa     ymm1, ymm9
    vmovdqa     ymm2, ymm10
    vmovdqa     ymm3, ymm11
    vmovdqa     ymm4, ymm12
    vmovdqa     ymm5, ymm13
    vmovdqa     ymm6, ymm14
    vmovdqa     ymm7, ymm15
%endmacro

; One pass of the 1-D IDCT on 8 vectors of 8 dwords, using the same steps as
; jidctint.c.  The DCT is performed across the eight registers, so each dword
; lane is an independent 1-D IDCT.
;
; In: ymm0-ymm7 = inputs 0-7
; Out: ymm0-ymm7 = outputs 0-7 (descaled, and range-limited in pass 2)
; Uses ymm8-ymm15
; %1 = pass (1 or 2)

%macro DODCT 1
    ; Even part

    vpaddd      ymm8, ymm2, ymm6
    vpmulld     ymm8, ymm8, [rel PD_F0541]      ; ymm8 = z1
    vpmulld     ymm9, ymm6, [rel PD_MF1847]
    vpaddd      ymm9, ymm9, ymm8                ; ymm9 = tmp2
    vpmulld     ymm10, ymm2, [rel PD_F0765]
    vpaddd      ymm10, ymm10, ymm8              ; ymm10 = tmp3

    vpaddd      ymm11, ymm0, ymm4
    vpslld      ymm11, ymm11, CONST_BITS        ; ymm11 = tmp0
    vpsubd      ymm0, ymm0, ymm4
    vpslld      ymm0, ymm0, CONST_BITS          ; ymm0 = tmp1

    vpaddd      ymm2, ymm11, ymm10              ; ymm2 = tmp10
    vpsubd      ymm6, ymm11, ymm10              ; ymm6 = tmp13
    vpaddd      ymm4, ymm0, ymm9                ; ymm4 = tmp11
    vpsubd      ymm8, ymm0, ymm9                ; ymm8 = tmp12

    ; Odd part (tmp0 = in7, tmp1 = in5, tmp2 = in3, tmp3 = in1)

    vpaddd      ymm9, ymm7, ymm1                ; ymm9 = z1
    vpaddd      ymm10, ymm5, ymm3               ; ymm10 = z2
    vpaddd      ymm11, ymm7, ymm3               ; ymm11 = z3
    vpaddd      ymm12, ymm5, ymm1               ; ymm12 = z4
    vpaddd      ymm13, ymm11, ymm12
    vpmulld     ymm13, ymm13, [rel PD_F1175]    ; ymm13 = z5

    vpmulld     ymm7, ymm7, [rel PD_F0298]
    vpmulld     ymm5, ymm5, [rel PD_F2053]
    vpmulld     ymm3, ymm3, [rel PD_F3072]
    vpmulld     ymm1, ymm1, [rel PD_F1501]
    vpmulld     ymm9, ymm9, [rel PD_MF0899]
    vpmulld     ymm10, ymm10, [rel PD_MF2562]
    vpmulld     ymm11, ymm11, [rel PD_MF1961]
    vpmulld     ymm12, ymm12, [rel PD_MF0390]

    vpaddd      ymm11, ymm11, ymm13             ; z3 += z5
    vpaddd      ymm12, ymm12, ymm13             ; z4 += z5

    vpaddd      ymm7, ymm7, ymm9
    vpaddd      ymm7, ymm7, ymm11               ; ymm7 = tmp0
    vpaddd      ymm5, ymm5, ymm10
    vpaddd      ymm5, ymm5, ymm12               ; ymm5 = tmp1
    vpaddd      ymm3, ymm3, ymm10
    vpaddd      ymm3, ymm3, ymm11               ; ymm3 = tmp2
    vpaddd      ymm1, ymm1, ymm9
    vpaddd      ymm1, ymm1, ymm12               ; ymm1 = tmp3

    ; Final output stage

    vpaddd      ymm0, ymm2, ymm1                ; ymm0 = out0
    vpsubd      ymm9, ymm2, ymm1                ; ymm9 = out7
    vpaddd      ymm10, ymm4, ymm3               ; ymm10 = out1
    vpsubd      ymm11, ymm4, ymm3               ; ymm11 = out6
    vpaddd      ymm12, ymm8, ymm5               ; ymm12 = out2
    vpsubd      ymm13, ymm8, ymm5               ; ymm13 = out5
    vpaddd      ymm14, ymm6, ymm7               ; ymm14 = out3
    vpsubd      ymm15, ymm6, ymm7               ; ymm15 = out4

    DESCALE     %1, ymm0, ymm0
    DESCALE     %1, ymm1, ymm10
    DESCALE     %1, ymm2, ymm12
    DESCALE     %1, ymm3, ymm14
    DESCALE     %1, ymm4, ymm15
    DESCALE     %1, ymm5, ymm13
    DESCALE     %1, ymm6, ymm11
    DESCALE     %1, ymm7, ymm9
%endmacro

; %1 = pass, %2 = destination, %3 = source
;
; Pass 1:  %2 = (%3 + 2^11) >> 12
; Pass 2:  %2 = range_limit[((%3 + 2^16) >> 17) & RANGE_MASK], computed as
;          min(max(sext14((%3 + 2^16) >> 17) + 2048, 0), 4095), where
;          sext14((y) >> 17) == (y << 1) >> 18 (arithmetic)

%macro DESCALE 3
%if %1 == 1
    vpaddd      %2, %3, [rel PD_DESCALE_P1]
    vpsrad      %2, %2, DESCALE_P1
%else
    vpaddd      %2, %3, [rel PD_DESCALE_P2]
    vpslld      %2, %2, 1
    vpsrad      %2, %2, DESCALE_P2 + 1
    vpaddd      %2, %2, [rel PD_CENTERJ12SAMP]
    vpmaxsd     %2, %2, [rel PD_ZERO]
    vpminsd     %2, %2, [rel PD_MAXJ12SAMP]
%endif
%endmacro

; --------------------------------------------------------------------------
;
; Perform dequantization and inverse DCT on one block of coefficients.
;
; GLOBAL(int)
; jsimd12_idct_islow_avx2(void *dct_table, JCOEFPTR coef_block,
;                         J12SAMPARRAY output_buf, JDIMENSION output_col)
;
; Returns 1 if the block was processed, or 0 (without storing anything) if a
; dequantized coefficient is out of range (see above.)
;
; r10 = void *dct_table (ISLOW_MULT_TYPE = int)
; r11 = JCOEFPTR coef_block
; r12 = J12SAMPARRAY output_buf
; r13d = JDIMENSION output_col

    align       32
    GLOBAL_FUNCTION(jsimd12_idct_islow_avx2)

EXTN(jsimd12_idct_islow_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    PUSH_XMM    8
    COLLECT_ARGS 4

    ; -- Dequantize:  ymm<r> = row r of coef_block * dct_table (32-bit)

    vpmovsxwd   ymm0, XMMWORD [BLKROW(0, r11, SIZEOF_JCOEF)]
    vpmulld     ymm0, ymm0, [BLKROW(0, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm1, XMMWORD [BLKROW(1, r11, SIZEOF_JCOEF)]
    vpmulld     ymm1, ymm1, [BLKROW(1, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm2, XMMWORD [BLKROW(2, r11, SIZEOF_JCOEF)]
    vpmulld     ymm2, ymm2, [BLKROW(2, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm3, XMMWORD [BLKROW(3, r11, SIZEOF_JCOEF)]
    vpmulld     ymm3, ymm3, [BLKROW(3, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm4, XMMWORD [BLKROW(4, r11, SIZEOF_JCOEF)]
    vpmulld     ymm4, ymm4, [BLKROW(4, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm5, XMMWORD [BLKROW(5, r11, SIZEOF_JCOEF)]
    vpmulld     ymm5, ymm5, [BLKROW(5, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm6, XMMWORD [BLKROW(6, r11, SIZEOF_JCOEF)]
    vpmulld     ymm6, ymm6, [BLKROW(6, r10, SIZEOF_ISLOW_MULT_TYPE12)]
    vpmovsxwd   ymm7, XMMWORD [BLKROW(7, r11, SIZEOF_JCOEF)]
    vpmulld     ymm7, ymm7, [BLKROW(7, r10, SIZEOF_ISLOW_MULT_TYPE12)]

    ; -- Range check:  max |d| <= 32767?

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
    vpcmpgtd    ymm8, ymm8, [rel PD_MAXDEQUANT]
    vptest      ymm8, ymm8
    jnz         near .outofrange

    ; -- Pass 1:  process columns (each register is a row, so each lane is a
    ;    column.)

    DODCT       1

    ; -- Pass 2:  process rows

    TRANSPOSE8X8D
    DODCT       2
    TRANSPOSE8X8D                       ; ymm0-ymm7 = output rows 0-7

    ; -- Store the output samples (0..4095, so vpackssdw does not saturate.)

    mov         eax, r13d               ; output_col
    vpackssdw   ymm8, ymm0, ymm1
    vpermq      ymm8, ymm8, 0xD8        ; (row 0 | row 1)
    mov         rdxp, J12SAMPROW [r12 + 0 * SIZEOF_J12SAMPROW]
    mov         rcxp, J12SAMPROW [r12 + 1 * SIZEOF_J12SAMPROW]
    vmovdqu     XMMWORD [rdx + rax * SIZEOF_J12SAMPLE], xmm8
    vextracti128 XMMWORD [rcx + rax * SIZEOF_J12SAMPLE], ymm8, 1
    vpackssdw   ymm8, ymm2, ymm3
    vpermq      ymm8, ymm8, 0xD8        ; (row 2 | row 3)
    mov         rdxp, J12SAMPROW [r12 + 2 * SIZEOF_J12SAMPROW]
    mov         rcxp, J12SAMPROW [r12 + 3 * SIZEOF_J12SAMPROW]
    vmovdqu     XMMWORD [rdx + rax * SIZEOF_J12SAMPLE], xmm8
    vextracti128 XMMWORD [rcx + rax * SIZEOF_J12SAMPLE], ymm8, 1
    vpackssdw   ymm8, ymm4, ymm5
    vpermq      ymm8, ymm8, 0xD8        ; (row 4 | row 5)
    mov         rdxp, J12SAMPROW [r12 + 4 * SIZEOF_J12SAMPROW]
    mov         rcxp, J12SAMPROW [r12 + 5 * SIZEOF_J12SAMPROW]
    vmovdqu     XMMWORD [rdx + rax * SIZEOF_J12SAMPLE], xmm8
    vextracti128 XMMWORD [rcx + rax * SIZEOF_J12SAMPLE], ymm8, 1
    vpackssdw   ymm8, ymm6, ymm7
    vpermq      ymm8, ymm8, 0xD8        ; (row 6 | row 7)
    mov         rdxp, J12SAMPROW [r12 + 6 * SIZEOF_J12SAMPROW]
    mov         rcxp, J12SAMPROW [r12 + 7 * SIZEOF_J12SAMPROW]
    vmovdqu     XMMWORD [rdx + rax * SIZEOF_J12SAMPLE], xmm8
    vextracti128 XMMWORD [rcx + rax * SIZEOF_J12SAMPLE], ymm8, 1

    mov         eax, 1
    jmp         short .return

.outofrange:
    xor         eax, eax

.return:
    vzeroupper
    UNCOLLECT_ARGS 4
    POP_XMM     8
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
