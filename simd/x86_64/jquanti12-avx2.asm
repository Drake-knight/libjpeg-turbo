;
; Integer Quantization for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; The C implementation (quantize() in jcdctmgr.c) computes, for each of the 64
; coefficients,
;
;   t = |x| + (q >> 1)
;   y = (t >= q) ? t / q : 0          (integer division, i.e. floor(t / q))
;   coef = (JCOEF)(x < 0 ? -y : y)    (truncation to 16 bits, not saturation)
;
; where x is the DCT output (workspace) and q is the divisor (quantval << 3 for
; the accurate integer DCT or the scaled quantval for the fast integer DCT.)
; Since t >= 0 and q >= 1, (t >= q) ? t / q : 0 == floor(t / q).
;
; Here, floor(t / q) is computed using single-precision floating point
; division, which is exact in this context:
;
; - Range of x:  the inputs of the forward DCT are 16-bit samples minus
;   CENTERJ12SAMPLE, so they are in the range [-34816, 30719] even if the
;   samples were not range-limited (for instance, with JCS_YCbCr input and
;   output color spaces, in which case no color conversion is performed.)
;   The largest possible magnitude of a coefficient is then 2228224 for the
;   accurate integer DCT (the DC coefficient of a block of -34816s) and
;   approximately 3.52 million (the sum of the absolute values of each
;   output's weights multiplied by 34816, plus rounding) for the fast integer
;   DCT.  Thus |x| < 2^22, with ample margin.
;
;   With a 4-byte long (Win64, x32), DCTELEM is 32-bit, and intermediate
;   values in the second pass of the accurate integer DCT can overflow (signed
;   integer overflow in the C implementation), even if the samples are in the
;   range [0, 4095].  If the result wraps, then the bound still holds:  the
;   first pass does not overflow, the outputs in rows 0 and 4 are sums of
;   first-pass outputs that are not multiplied, so their computation does not
;   overflow either, and every other output is a 32-bit value descaled by 14
;   bits, so its magnitude is at most 2^17.  The largest product in the fast
;   integer DCT is less than 2^30, so it does not overflow.
;
; - Range of q:  quantval is a UINT16, so q <= 65535 << 3 = 524280 for the
;   accurate integer DCT and q <= 1008657 for the fast integer DCT.  Thus
;   1 <= q < 2^20.  (q == 0 can only occur if the application stores 0 in a
;   quantization table, which jpeg_add_quant_table() does not allow and which
;   causes undefined behavior (division by zero) in the C implementation.)
;
; - Thus t + q < 2^22 + 2^19 + 2^20 < 2^23.  Both t and q are exactly
;   representable in single precision, and if t / q is not an integer, then
;   the distance from t / q to the next integer, floor(t / q) + 1, is at least
;   1 / q, whereas the floating point spacing near that integer is at most
;   (floor(t / q) + 1) * 2^-23 <= (t + q) / q * 2^-23 < 1 / q.  Thus, in any
;   rounding mode, the floating point quotient is >= floor(t / q) and
;   < floor(t / q) + 1, so truncating it yields exactly floor(t / q).
;
; This implementation assumes that floating point exceptions are masked in
; MXCSR (the default.)  An application that unmasks the precision (inexact)
; exception will receive a floating point exception from vdivps.

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------
    SECTION     SEG_CONST

    ALIGNZ      32
    GLOBAL_DATA(jconst_quantize12_avx2)

EXTN(jconst_quantize12_avx2):

; The SIMD dispatcher checks the first element of this table against
; sizeof(DCTELEM), so PD_SIZEOF_DCTELEM must remain first.  The dispatcher
; reads only one dword, but the value is repeated 8 times so that it occupies a
; full YMMWORD and the table entries that follow it remain 32-byte-aligned.
; (That is for performance only.  This implementation does not use any
; instructions that require aligned memory operands.)
PD_SIZEOF_DCTELEM  times 8 dd  SIZEOF_DCTELEM12
%if SIZEOF_DCTELEM12 == 8
; vpermd indices that restore the order of 16 quantized coefficients after
; vshufps and vpackusdw (see below)
PD_PACK_PERM               dd  0, 4, 1, 5, 2, 6, 3, 7
%endif

    ALIGNZ      32

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

; Quantize 8 coefficients
;
; %1 = ymm register containing 8 coefficients (dwords, in), quantized
;      coefficients (dwords, low 16 bits only, out)
; %2 = ymm register containing 8 divisors (dwords, in, destroyed)
; %3, %4 = temporary ymm registers
; ymm7 = { 0x0000FFFF 0x0000FFFF .. }

%macro QUANTIZE8 4
    vpabsd      %3, %1                  ; %3 = |x|
    vpsrld      %4, %2, 1               ; %4 = q >> 1
    vpaddd      %3, %3, %4              ; %3 = t = |x| + (q >> 1)
    vcvtdq2ps   %3, %3
    vcvtdq2ps   %2, %2
    vdivps      %3, %3, %2
    vcvttps2dq  %3, %3                  ; %3 = floor(t / q)
    vpsignd     %1, %3, %1              ; %1 = (x < 0) ? -floor(t / q) : ...
                                        ; (x == 0 yields 0, as does the C code)
    vpand       %1, %1, ymm7            ; truncate to 16 bits
%endmacro

; Quantize 16 coefficients, starting at coefficient %1, and store them into
; coef_block
;
; ymm6 = PD_PACK_PERM (if SIZEOF_DCTELEM12 == 8)
; ymm7 = { 0x0000FFFF 0x0000FFFF .. }

%macro QUANTIZE16 1
%if SIZEOF_DCTELEM12 == 8
    ; Keep the low dword of each qword.  vshufps selects dwords 0 and 2 of each
    ; 128-bit lane of both sources, so ymm0 = x(0 1 4 5 2 3 6 7) and
    ; ymm1 = x(8 9 12 13 10 11 14 15), relative to %1.  The divisors are
    ; shuffled in the same way.  |x| < 2^22 and q < 2^20, so no information is
    ; lost.
    vmovdqu     ymm0, YMMWORD [r12 + ((%1) + 0) * SIZEOF_DCTELEM12]
    vmovdqu     ymm4, YMMWORD [r12 + ((%1) + 4) * SIZEOF_DCTELEM12]
    vshufps     ymm0, ymm0, ymm4, 0x88
    vmovdqu     ymm1, YMMWORD [r12 + ((%1) + 8) * SIZEOF_DCTELEM12]
    vmovdqu     ymm5, YMMWORD [r12 + ((%1) + 12) * SIZEOF_DCTELEM12]
    vshufps     ymm1, ymm1, ymm5, 0x88
    vmovdqu     ymm2, YMMWORD [r11 + ((%1) + 0) * SIZEOF_DCTELEM12]
    vmovdqu     ymm4, YMMWORD [r11 + ((%1) + 4) * SIZEOF_DCTELEM12]
    vshufps     ymm2, ymm2, ymm4, 0x88
    vmovdqu     ymm3, YMMWORD [r11 + ((%1) + 8) * SIZEOF_DCTELEM12]
    vmovdqu     ymm5, YMMWORD [r11 + ((%1) + 12) * SIZEOF_DCTELEM12]
    vshufps     ymm3, ymm3, ymm5, 0x88
%else
    vmovdqu     ymm0, YMMWORD [r12 + ((%1) + 0) * SIZEOF_DCTELEM12]
    vmovdqu     ymm1, YMMWORD [r12 + ((%1) + 8) * SIZEOF_DCTELEM12]
    vmovdqu     ymm2, YMMWORD [r11 + ((%1) + 0) * SIZEOF_DCTELEM12]
    vmovdqu     ymm3, YMMWORD [r11 + ((%1) + 8) * SIZEOF_DCTELEM12]
%endif

    QUANTIZE8   ymm0, ymm2, ymm4, ymm5
    QUANTIZE8   ymm1, ymm3, ymm4, ymm5

    ; All dwords are now in the range [0, 65535], so vpackusdw does not
    ; saturate, and the low 16 bits of each quantized coefficient are retained.
    vpackusdw   ymm0, ymm0, ymm1
%if SIZEOF_DCTELEM12 == 8
    ; ymm0 = (0 1 4 5 8 9 12 13 | 2 3 6 7 10 11 14 15) -> (0 1 2 3 .. 15)
    vpermd      ymm0, ymm6, ymm0
%else
    ; ymm0 = (0 1 2 3 8 9 10 11 | 4 5 6 7 12 13 14 15) -> (0 1 2 3 .. 15)
    vpermq      ymm0, ymm0, 0xD8
%endif
    vmovdqu     YMMWORD [r10 + (%1) * SIZEOF_JCOEF], ymm0
%endmacro

; --------------------------------------------------------------------------
;
; Quantize/descale the coefficients, and store into coef_block
;
; GLOBAL(void)
; jsimd12_quantize_avx2(JCOEFPTR coef_block, DCTELEM *divisors,
;                       DCTELEM *workspace)
;
; r10 = JCOEFPTR coef_block
; r11 = DCTELEM *divisors
; r12 = DCTELEM *workspace

    align       32
    GLOBAL_FUNCTION(jsimd12_quantize_avx2)

EXTN(jsimd12_quantize_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    COLLECT_ARGS 3

%if SIZEOF_DCTELEM12 == 8
    vmovdqu     ymm6, YMMWORD [rel PD_PACK_PERM]
%endif
    vpcmpeqd    ymm7, ymm7, ymm7
    vpsrld      ymm7, ymm7, 16          ; ymm7 = { 0x0000FFFF 0x0000FFFF .. }

    QUANTIZE16  0
    QUANTIZE16  16
    QUANTIZE16  32
    QUANTIZE16  48

    vzeroupper
    UNCOLLECT_ARGS 3
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
