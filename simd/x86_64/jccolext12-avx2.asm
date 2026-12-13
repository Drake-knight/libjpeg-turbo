;
; RGB-to-YCbCr Color Conversion for 12-bit Data Precision (64-bit AVX2)
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; This file should be assembled with NASM (Netwide Assembler) or Yasm.

%include "jcolsamp12.inc"

%define PIXEL_BYTES  (RGB_PIXELSIZE * SIZEOF_J12SAMPLE)
%define TAIL_BYTES   (16 * PIXEL_BYTES)    ; size of the tail buffer

; --------------------------------------------------------------------------
;
; Convert some rows of samples to the JPEG colorspace.
;
; GLOBAL(void)
; jsimd12_rgb_ycc_convert_avx2(JDIMENSION img_width, J12SAMPARRAY input_buf,
;                              J12SAMPIMAGE output_buf, JDIMENSION output_row,
;                              int num_rows)
;
; r10d = JDIMENSION img_width
; r11 = J12SAMPARRAY input_buf
; r12 = J12SAMPIMAGE output_buf
; r13d = JDIMENSION output_row
; r14d = int num_rows
;
; 16 pixels are converted at a time.  The input rows are supplied by the
; application and contain exactly img_width pixels, so the last 1-15 pixels of
; each row are first copied to a buffer on the stack, so that no samples beyond
; the end of the row are read.  The output rows are allocated by the library
; with a width that is padded to a multiple of 32 samples (see alloc_sarray()
; in jmemmgr.c), so the last 16 output samples of each row are stored in full.

    align       32
    GLOBAL_FUNCTION(jsimd12_rgb_ycc_convert_avx2)

EXTN(jsimd12_rgb_ycc_convert_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    push        r15
    and         rsp, byte (-SIZEOF_YMMWORD)  ; align to 256 bits
    ; Allocate stack space for the tail buffer, which ends at r15.
    mov         r15, rsp
    sub         rsp, TAIL_BYTES
    COLLECT_ARGS 5

    mov         eax, r10d
    test        rax, rax
    jz          near .return
    test        r14d, r14d
    jle         near .return

.rowloop:
    mov         eax, r13d                         ; output_row
    mov         rdxp, J12SAMPARRAY [r12 + 0 * SIZEOF_J12SAMPARRAY]
    mov         r8p, J12SAMPARRAY [r12 + 1 * SIZEOF_J12SAMPARRAY]
    mov         r9p, J12SAMPARRAY [r12 + 2 * SIZEOF_J12SAMPARRAY]
    mov         rdxp, J12SAMPROW [rdx + rax * SIZEOF_J12SAMPROW]  ; outptr0
    mov         r8p, J12SAMPROW [r8 + rax * SIZEOF_J12SAMPROW]    ; outptr1
    mov         r9p, J12SAMPROW [r9 + rax * SIZEOF_J12SAMPROW]    ; outptr2
    mov         rsip, J12SAMPROW [r11]                            ; inptr
    mov         ecx, r10d                                         ; col

    cmp         rcx, byte 16
    jb          near .tail

.columnloop:
%if RGB_PIXELSIZE == 3
    DEINTERLEAVE3 rsi
%else
    DEINTERLEAVE4 rsi
%endif

    ; The C implementation masks the samples to 12 bits (see RANGE_LIMIT() in
    ; jccolor.c.)
    vpand       ymmR, ymmR, [rel PW_MAXJ12SAMP]
    vpand       ymmG, ymmG, [rel PW_MAXJ12SAMP]
    vpand       ymmB, ymmB, [rel PW_MAXJ12SAMP]

    vpunpcklwd  ymm0, ymmR, ymmG        ; ymm0 = (R G) pixels 0-3, 8-11
    vpunpckhwd  ymm1, ymmR, ymmG        ; ymm1 = (R G) pixels 4-7, 12-15
    vpunpcklwd  ymm2, ymmB, ymmG        ; ymm2 = (B G) pixels 0-3, 8-11
    vpunpckhwd  ymm3, ymmB, ymmG        ; ymm3 = (B G) pixels 4-7, 12-15

    ; (Original)
    ; Y  =  0.29900 * R + 0.58700 * G + 0.11400 * B
    ; Cb = -0.16874 * R - 0.33126 * G + 0.50000 * B + CENTERJ12SAMPLE
    ; Cr =  0.50000 * R - 0.41869 * G - 0.08131 * B + CENTERJ12SAMPLE
    ;
    ; (This implementation)
    ; Y  =  0.29900 * R + 0.29350 * G + 0.11400 * B + 0.29350 * G
    ; Cb = -0.16874 * R - 0.33126 * G + 0.50000 * B + CENTERJ12SAMPLE
    ; Cr = -0.08131 * B - 0.41869 * G + 0.50000 * R + CENTERJ12SAMPLE
    ;
    ; All of the arithmetic is performed with the same integers as in the C
    ; implementation (with FIX(0.58700) = 2 * 19235), and every value is
    ; less than 2^28, so the results are identical.  The (R G) and (B G) dwords
    ; are R + (G << 16) and B + (G << 16), so 0.50000 * R and 0.50000 * B
    ; (scaled up by 16 bits) are ((R G) << 16) >> 1 and ((B G) << 16) >> 1.

    ; -- Y

    vpmaddwd    ymm4, ymm0, [rel PW_F0299_F0293]
    vpmaddwd    ymm5, ymm2, [rel PW_F0114_F0293]
    vpaddd      ymm4, ymm4, ymm5
    vpaddd      ymm4, ymm4, [rel PD_ONEHALF]
    vpsrld      ymm4, ymm4, SCALEBITS
    vpmaddwd    ymm5, ymm1, [rel PW_F0299_F0293]
    vpmaddwd    ymm6, ymm3, [rel PW_F0114_F0293]
    vpaddd      ymm5, ymm5, ymm6
    vpaddd      ymm5, ymm5, [rel PD_ONEHALF]
    vpsrld      ymm5, ymm5, SCALEBITS
    vpackusdw   ymm4, ymm4, ymm5        ; ymm4 = Y pixels 0-15
    vmovdqu     YMMWORD [rdx], ymm4

    ; -- Cb

    vpmaddwd    ymm4, ymm0, [rel PW_MF016_MF033]
    vpslld      ymm5, ymm2, 16
    vpsrld      ymm5, ymm5, 1
    vpaddd      ymm4, ymm4, ymm5
    vpaddd      ymm4, ymm4, [rel PD_ONEHALFM1_CJ]
    vpsrld      ymm4, ymm4, SCALEBITS
    vpmaddwd    ymm5, ymm1, [rel PW_MF016_MF033]
    vpslld      ymm6, ymm3, 16
    vpsrld      ymm6, ymm6, 1
    vpaddd      ymm5, ymm5, ymm6
    vpaddd      ymm5, ymm5, [rel PD_ONEHALFM1_CJ]
    vpsrld      ymm5, ymm5, SCALEBITS
    vpackusdw   ymm4, ymm4, ymm5        ; ymm4 = Cb pixels 0-15
    vmovdqu     YMMWORD [r8], ymm4

    ; -- Cr

    vpmaddwd    ymm4, ymm2, [rel PW_MF008_MF041]
    vpslld      ymm5, ymm0, 16
    vpsrld      ymm5, ymm5, 1
    vpaddd      ymm4, ymm4, ymm5
    vpaddd      ymm4, ymm4, [rel PD_ONEHALFM1_CJ]
    vpsrld      ymm4, ymm4, SCALEBITS
    vpmaddwd    ymm5, ymm3, [rel PW_MF008_MF041]
    vpslld      ymm6, ymm1, 16
    vpsrld      ymm6, ymm6, 1
    vpaddd      ymm5, ymm5, ymm6
    vpaddd      ymm5, ymm5, [rel PD_ONEHALFM1_CJ]
    vpsrld      ymm5, ymm5, SCALEBITS
    vpackusdw   ymm4, ymm4, ymm5        ; ymm4 = Cr pixels 0-15
    vmovdqu     YMMWORD [r9], ymm4

    add         rsi, 16 * PIXEL_BYTES
    add         rdx, 16 * SIZEOF_J12SAMPLE
    add         r8, 16 * SIZEOF_J12SAMPLE
    add         r9, 16 * SIZEOF_J12SAMPLE
    sub         rcx, byte 16
    cmp         rcx, byte 16
    jae         near .columnloop
    test        rcx, rcx
    jz          short .nextrow

.tail:
    ; Copy the remaining 1-15 pixels to the (zeroed) tail buffer, and convert
    ; 16 pixels from there.
    vpxor       ymm0, ymm0, ymm0
%assign i 1
%rep TAIL_BYTES / SIZEOF_YMMWORD
    vmovdqa     YMMWORD [r15 - i * SIZEOF_YMMWORD], ymm0
%assign i i + 1
%endrep
    imul        ecx, ecx, PIXEL_BYTES
    lea         rdi, [r15 - TAIL_BYTES]
    rep movsb
    lea         rsi, [r15 - TAIL_BYTES]
    mov         ecx, 16
    jmp         near .columnloop

.nextrow:
    add         r11, byte SIZEOF_J12SAMPROW
    inc         r13d
    dec         r14d
    jg          near .rowloop

.return:
    vzeroupper
    UNCOLLECT_ARGS 5
    lea         rsp, [rbp - 8]
    pop         r15
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
