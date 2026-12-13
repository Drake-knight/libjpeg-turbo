;
; Fancy (Triangle Filter) Upsampling for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; This file implements the same algorithm as the 12-bit instance of
; h2v2_fancy_upsample() in jdsample.c.  For each column, the C implementation
; computes the vertical sum s = 3 * (nearer input sample) + (further input
; sample), and then the two output samples
;
;   (3 * s[i] + s[i - 1] + 8) >> 4  and  (3 * s[i] + s[i + 1] + 7) >> 4,
;
; where s[-1] is replaced by s[0] in the first column and s[width] is replaced
; by s[width - 1] in the last column.  The input samples are in the range
; [0, 4095] (they are produced by the inverse DCT, which limits its output to
; that range), so s <= 16380 and every value is at most
; 4 * 16380 + 8 = 65528.  Thus, this implementation uses unsigned 16-bit
; arithmetic and logical right shifts, and the output is identical to that of
; the C implementation.
;
; 16 input columns are processed at a time.  s[i - 1] and s[i + 1] are
; obtained by shifting the vertical sums of the current block and of the
; previous or next block across the block boundary.  The first and last
; columns are handled entirely in registers:  the vertical sum of the first
; column is broadcast to form the "previous block" of the first block, and in
; the last block, the vertical sum of the last column is blended into the
; position of s[width] using a mask loaded from a table at an offset that
; depends on the width.  Thus, this implementation treats the input rows as
; read-only and stores only the output samples.  (The 8-bit SIMD
; implementations store a copy of the last input sample beyond the end of each
; input row and use the output rows as temporary storage.)  This is a
; deliberate design decision, consistent with the handling of the ends of
; rows in the 12-bit color converters.
;
; downsampled_width is at least 3 when the upsampler is initialized, but it can
; be 2 after jpeg_crop_scanline(), which reinitializes the upsampler only if
; downsampled_width becomes less than 2.  This implementation handles a width
; of 2 as well.
;
; The input rows and output rows are allocated by the library with widths
; that are padded to a multiple of 32 samples (see alloc_sarray() in
; jmemmgr.c), so reading the 16-sample input block that contains the last
; column and storing the 32 corresponding output samples (some of which are
; beyond the end of the output row) does not access memory outside of the
; rows.

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------
    SECTION     SEG_CONST

    ALIGNZ      32
    GLOBAL_DATA(jconst_fancy_upsample12_avx2)

EXTN(jconst_fancy_upsample12_avx2):

PW_SEVEN        times 16 dw  7
PW_EIGHT        times 16 dw  8
; Loading 16 words starting at word (15 - p) of this table yields a mask in
; which only word p is set.
PW_EDGEMASK     times 15 dw  0
                dw  0xFFFF
                times 16 dw  0

    ALIGNZ      32

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

; Compute 32 output samples from 16 vertical sums and store them.
;
; %1 = vertical sums of the previous block (only the last word is used)
; %2 = vertical sums of the current block
; %3 = vertical sums of the next block (only the first word is used)
; %4 = output address
; %5 = 1 if ymm7 contains the mask for the last column, 0 otherwise
; Uses ymm8-ymm11

%macro UPSAMPLE16 5
    vperm2i128  ymm8, %1, %2, 0x21      ; ymm8 = (%1 hi | %2 lo)
    vpalignr    ymm8, %2, ymm8, 14      ; ymm8 = s[i - 1]
    vperm2i128  ymm9, %2, %3, 0x21      ; ymm9 = (%2 hi | %3 lo)
    vpalignr    ymm9, ymm9, %2, 2       ; ymm9 = s[i + 1]
%if %5
    vpblendvb   ymm9, ymm9, %2, ymm7    ; s[width] = s[width - 1]
%endif

    vpsllw      ymm10, %2, 1
    vpaddw      ymm10, ymm10, %2        ; ymm10 = 3 * s[i]
    vpaddw      ymm8, ymm8, ymm10
    vpaddw      ymm8, ymm8, [rel PW_EIGHT]
    vpsrlw      ymm8, ymm8, 4           ; ymm8 = even output samples
    vpaddw      ymm9, ymm9, ymm10
    vpaddw      ymm9, ymm9, [rel PW_SEVEN]
    vpsrlw      ymm9, ymm9, 4           ; ymm9 = odd output samples

    vpunpcklwd  ymm10, ymm8, ymm9       ; (out 0-7 | out 16-23)
    vpunpckhwd  ymm11, ymm8, ymm9       ; (out 8-15 | out 24-31)
    vperm2i128  ymm8, ymm10, ymm11, 0x20
    vperm2i128  ymm9, ymm10, ymm11, 0x31
    vmovdqu     YMMWORD [%4 + 0 * SIZEOF_YMMWORD], ymm8
    vmovdqu     YMMWORD [%4 + 1 * SIZEOF_YMMWORD], ymm9
%endmacro

; Load 16 input columns and compute the vertical sums.
;
; %1 = vertical sums using the row above
; %2 = vertical sums using the row below
; Uses ymm6

%macro VSUM16 2
    vmovdqu     ymm6, YMMWORD [rsi]     ; ymm6 = nearest row
    vpsllw      %1, ymm6, 1
    vpaddw      ymm6, ymm6, %1          ; ymm6 = 3 * nearest row
    vpaddw      %1, ymm6, YMMWORD [rdx]  ; + row above
    vpaddw      %2, ymm6, YMMWORD [rdi]  ; + row below
%endmacro

; --------------------------------------------------------------------------
;
; Fancy processing for the common case of 2:1 horizontal and 2:1 vertical.
;
; GLOBAL(void)
; jsimd12_h2v2_fancy_upsample_avx2(int max_v_samp_factor,
;                                  JDIMENSION downsampled_width,
;                                  J12SAMPARRAY input_data,
;                                  J12SAMPARRAY *output_data_ptr)
;
; r10d = int max_v_samp_factor
; r11d = JDIMENSION downsampled_width
; r12 = J12SAMPARRAY input_data
; r13 = J12SAMPARRAY *output_data_ptr

    align       32
    GLOBAL_FUNCTION(jsimd12_h2v2_fancy_upsample_avx2)

EXTN(jsimd12_h2v2_fancy_upsample_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    PUSH_XMM    4
    COLLECT_ARGS 4

    test        r11d, r11d
    jz          near .return
    test        r10d, r10d
    jle         near .return

    mov         r13p, J12SAMPARRAY [r13]  ; output_data

.rowloop:
    mov         rdxp, J12SAMPROW [r12 - 1 * SIZEOF_J12SAMPROW]  ; row above
    mov         rsip, J12SAMPROW [r12 + 0 * SIZEOF_J12SAMPROW]  ; nearest row
    mov         rdip, J12SAMPROW [r12 + 1 * SIZEOF_J12SAMPROW]  ; row below
    mov         r8p, J12SAMPROW [r13 + 0 * SIZEOF_J12SAMPROW]   ; outptr0
    mov         r9p, J12SAMPROW [r13 + 1 * SIZEOF_J12SAMPROW]   ; outptr1

    mov         ecx, r11d
    add         rcx, byte 15
    shr         rcx, 4                  ; rcx = number of blocks

    ; -- First block:  s[-1] = s[0]

    VSUM16      ymm1, ymm4
    vpbroadcastw ymm0, xmm1
    vpbroadcastw ymm3, xmm4

.columnloop:
    cmp         rcx, byte 1
    je          near .lastblock

    ; -- Load the next block, and process the current block.

    add         rsi, byte SIZEOF_YMMWORD
    add         rdx, byte SIZEOF_YMMWORD
    add         rdi, byte SIZEOF_YMMWORD
    VSUM16      ymm2, ymm5

    UPSAMPLE16  ymm0, ymm1, ymm2, r8, 0
    UPSAMPLE16  ymm3, ymm4, ymm5, r9, 0

    vmovdqa     ymm0, ymm1
    vmovdqa     ymm1, ymm2
    vmovdqa     ymm3, ymm4
    vmovdqa     ymm4, ymm5
    add         r8, byte 2 * SIZEOF_YMMWORD
    add         r9, byte 2 * SIZEOF_YMMWORD
    dec         rcx
    jmp         near .columnloop

.lastblock:
    ; -- Last block:  s[width] = s[width - 1].  The next block is not loaded,
    ;    since it may be beyond the end of the input rows.

    lea         eax, [r11 - 1]
    and         eax, byte 15            ; eax = position of the last column
    neg         rax
    lea         rcx, [rel PW_EDGEMASK]
    vmovdqu     ymm7, YMMWORD [rcx + (rax + 15) * SIZEOF_WORD]

    UPSAMPLE16  ymm0, ymm1, ymm1, r8, 1
    UPSAMPLE16  ymm3, ymm4, ymm4, r9, 1

    add         r12, byte SIZEOF_J12SAMPROW        ; input_data++
    add         r13, byte 2 * SIZEOF_J12SAMPROW    ; output_data += 2
    sub         r10d, byte 2                       ; outrow += 2
    jg          near .rowloop

.return:
    vzeroupper
    UNCOLLECT_ARGS 4
    POP_XMM     4
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
