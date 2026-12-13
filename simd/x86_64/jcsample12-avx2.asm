;
; Downsampling for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.
;
; The C implementation (h2v2_downsample() in jcsample.c) computes each output
; sample as
;
;   (_JSAMPLE)((in0[2 * i] + in0[2 * i + 1] + in1[2 * i] + in1[2 * i + 1] +
;               bias) >> 2)
;
; where bias alternates between 1 and 2 (beginning with 1) and the arithmetic
; is performed in int.  12-bit samples are stored in a 16-bit type, so they can
; have any 16-bit value (for instance, with the JCS_YCbCr input and JPEG color
; spaces, in which case no color conversion or range limiting is performed.)
; Thus, the sum is in the range [-131072, 131070], and the result of the right
; shift is in the range [-32768, 32767], so the result is never truncated when
; it is stored.  This implementation computes the sums using 32-bit integers
; (vpmaddwd), so it produces the same result as the C implementation for any
; input.  (This assumes, as do other parts of libjpeg-turbo, that the right
; shift of a negative signed integer is an arithmetic shift.)

%include "jsimdext.inc"
%include "jsimdcfg12.inc"

; --------------------------------------------------------------------------
    SECTION     SEG_TEXT
    BITS        64

; Downsample 16 (%1 = 2) or 8 (%1 = 1) samples
;
; ymm0, ymm2 = input row 0 (32 or 16 samples)
; ymm1, ymm3 = input row 1 (32 or 16 samples)
; ymm6 = { 1 1 1 1 .. } (words)
; ymm7 = { 1 2 1 2 .. } (dwords)
; Result: ymm0 = 16 or 8 output samples (words), in order

%macro DOWNSAMPLE 1
    vpmaddwd    ymm0, ymm0, ymm6        ; ymm0 = horizontal pair sums (dwords)
    vpmaddwd    ymm1, ymm1, ymm6
    vpaddd      ymm0, ymm0, ymm1
    vpaddd      ymm0, ymm0, ymm7
    vpsrad      ymm0, ymm0, 2
%if %1 == 2
    vpmaddwd    ymm2, ymm2, ymm6
    vpmaddwd    ymm3, ymm3, ymm6
    vpaddd      ymm2, ymm2, ymm3
    vpaddd      ymm2, ymm2, ymm7
    vpsrad      ymm2, ymm2, 2
    ; All dwords are in the range [-32768, 32767], so vpackssdw does not
    ; saturate.
    vpackssdw   ymm0, ymm0, ymm2        ; ymm0 = (0-3 8-11 | 4-7 12-15)
%else
    vpackssdw   ymm0, ymm0, ymm0        ; ymm0 = (0-3 0-3 | 4-7 4-7)
%endif
    vpermq      ymm0, ymm0, 0xD8        ; ymm0 = (0-3 4-7 | 8-11 12-15)
%endmacro

; --------------------------------------------------------------------------
;
; Downsample components from a single plane.
; This version handles the standard case of 2:1 horizontal and 2:1 vertical,
; without smoothing.
;
; GLOBAL(void)
; jsimd12_h2v2_downsample_avx2(JDIMENSION image_width, int max_v_samp_factor,
;                              JDIMENSION v_samp_factor,
;                              JDIMENSION width_in_blocks,
;                              J12SAMPARRAY input_data,
;                              J12SAMPARRAY output_data)
;
; r10d = JDIMENSION image_width
; r11 = int max_v_samp_factor
; r12d = JDIMENSION v_samp_factor
; r13d = JDIMENSION width_in_blocks
; r14 = J12SAMPARRAY input_data
; r15 = J12SAMPARRAY output_data

    align       32
    GLOBAL_FUNCTION(jsimd12_h2v2_downsample_avx2)

EXTN(jsimd12_h2v2_downsample_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    COLLECT_ARGS 6

    mov         ecx, r13d
    shl         rcx, 3                  ; imul rcx, DCTSIZE (rcx = output_cols)
    jz          near .return

    mov         edx, r10d

    ; -- expand_right_edge

    push        rcx
    shl         rcx, 1                  ; output_cols * 2
    sub         rcx, rdx
    jle         short .expand_end

    mov         rax, r11
    test        rax, rax
    jle         short .expand_end

    cld
    mov         rsi, r14                ; input_data
.expandloop:
    push        rax
    push        rcx

    mov         rdip, J12SAMPROW [rsi]
    lea         rdi, [rdi + rdx * SIZEOF_J12SAMPLE]
    mov         ax, J12SAMPLE [rdi - SIZEOF_J12SAMPLE]

    rep stosw

    pop         rcx
    pop         rax

    add         rsi, byte SIZEOF_J12SAMPROW
    dec         rax
    jg          short .expandloop

.expand_end:
    pop         rcx                     ; output_cols

    ; -- h2v2_downsample

    mov         eax, r12d               ; rowctr
    test        rax, rax
    jle         near .return

    mov         rdx, 0x0000000200000001 ; bias pattern
    vmovq       xmm7, rdx
    vpbroadcastq ymm7, xmm7             ; ymm7 = { 1, 2, 1, 2, 1, 2, 1, 2 }
    vpcmpeqw    ymm6, ymm6, ymm6
    vpsrlw      ymm6, ymm6, 15          ; ymm6 = { 1 1 1 1 .. } (words)

    mov         rsi, r14                ; input_data
    mov         rdi, r15                ; output_data
.rowloop:
    push        rcx
    push        rdi
    push        rsi

    mov         rdxp, J12SAMPROW [rsi + 0 * SIZEOF_J12SAMPROW]  ; inptr0
    mov         rsip, J12SAMPROW [rsi + 1 * SIZEOF_J12SAMPROW]  ; inptr1
    mov         rdip, J12SAMPROW [rdi]                          ; outptr

    ; output_cols is a multiple of 8, so the remainder after processing 16
    ; output samples per iteration is either 0 or 8.
    cmp         rcx, byte 16
    jb          short .columnloop_r8

.columnloop:
    vmovdqu     ymm0, YMMWORD [rdx + 0 * SIZEOF_YMMWORD]
    vmovdqu     ymm1, YMMWORD [rsi + 0 * SIZEOF_YMMWORD]
    vmovdqu     ymm2, YMMWORD [rdx + 1 * SIZEOF_YMMWORD]
    vmovdqu     ymm3, YMMWORD [rsi + 1 * SIZEOF_YMMWORD]

    DOWNSAMPLE  2

    vmovdqu     YMMWORD [rdi], ymm0

    sub         rcx, byte 16                     ; outcol
    add         rdx, byte 2 * SIZEOF_YMMWORD     ; inptr0
    add         rsi, byte 2 * SIZEOF_YMMWORD     ; inptr1
    add         rdi, byte 1 * SIZEOF_YMMWORD     ; outptr
    cmp         rcx, byte 16
    jae         short .columnloop
    test        rcx, rcx
    jz          short .nextrow

.columnloop_r8:
    vmovdqu     ymm0, YMMWORD [rdx]
    vmovdqu     ymm1, YMMWORD [rsi]

    DOWNSAMPLE  1

    vmovdqu     XMMWORD [rdi], xmm0     ; store exactly 8 output samples

.nextrow:
    pop         rsi
    pop         rdi
    pop         rcx

    add         rsi, byte 2 * SIZEOF_J12SAMPROW  ; input_data
    add         rdi, byte 1 * SIZEOF_J12SAMPROW  ; output_data
    dec         rax                              ; rowctr
    jg          near .rowloop

.return:
    vzeroupper
    UNCOLLECT_ARGS 6
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
