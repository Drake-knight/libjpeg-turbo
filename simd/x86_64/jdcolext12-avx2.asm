;
; YCbCr-to-RGB Color Conversion for 12-bit Data Precision (64-bit AVX2)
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
; Convert some rows of samples to the output colorspace.
;
; GLOBAL(void)
; jsimd12_ycc_rgb_convert_avx2(JDIMENSION out_width, J12SAMPIMAGE input_buf,
;                              JDIMENSION input_row, J12SAMPARRAY output_buf,
;                              int num_rows)
;
; r10d = JDIMENSION out_width
; r11 = J12SAMPIMAGE input_buf
; r12d = JDIMENSION input_row
; r13 = J12SAMPARRAY output_buf
; r14d = int num_rows
;
; 16 pixels are converted at a time.  The input rows are allocated by the
; library with a width that is padded to a multiple of 32 samples (see
; alloc_sarray() in jmemmgr.c), so the last 16 input samples of each row are
; loaded in full.  The output rows are supplied by the application and contain
; exactly out_width pixels, so the last 1-15 pixels of each row are converted
; into a buffer on the stack and then copied to the output row, and no samples
; beyond the end of the row are stored.

    align       32
    GLOBAL_FUNCTION(jsimd12_ycc_rgb_convert_avx2)

EXTN(jsimd12_ycc_rgb_convert_avx2):
    ENDBR64
    push        rbp
    mov         rbp, rsp
    push        r15
    and         rsp, byte (-SIZEOF_YMMWORD)  ; align to 256 bits
    ; Allocate stack space for the tail buffer, which ends at r15.
    mov         r15, rsp
    sub         rsp, TAIL_BYTES
    PUSH_XMM    3
    COLLECT_ARGS 5

    mov         eax, r10d
    test        rax, rax
    jz          near .return
    test        r14d, r14d
    jle         near .return

.rowloop:
    mov         eax, r12d                         ; input_row
    mov         r8p, J12SAMPARRAY [r11 + 0 * SIZEOF_J12SAMPARRAY]
    mov         r9p, J12SAMPARRAY [r11 + 1 * SIZEOF_J12SAMPARRAY]
    mov         rdxp, J12SAMPARRAY [r11 + 2 * SIZEOF_J12SAMPARRAY]
    mov         r8p, J12SAMPROW [r8 + rax * SIZEOF_J12SAMPROW]    ; inptr0
    mov         r9p, J12SAMPROW [r9 + rax * SIZEOF_J12SAMPROW]    ; inptr1
    mov         rdxp, J12SAMPROW [rdx + rax * SIZEOF_J12SAMPROW]  ; inptr2
    mov         rdip, J12SAMPROW [r13]                            ; outptr
    mov         ecx, r10d                                         ; col
    xor         eax, eax                ; no tail copy pending

    cmp         rcx, byte 16
    jb          near .tail

.columnloop:
    vmovdqu     ymm0, YMMWORD [r8]      ; ymm0 = Y
    vmovdqu     ymm1, YMMWORD [r9]
    vmovdqu     ymm2, YMMWORD [rdx]
    vpsubw      ymm1, ymm1, [rel PW_CENTERJ12SAMP]  ; ymm1 = Cb - 2048
    vpsubw      ymm2, ymm2, [rel PW_CENTERJ12SAMP]  ; ymm2 = Cr - 2048

    ; The C implementation computes (with x = Cb - CENTERJ12SAMPLE or
    ; Cr - CENTERJ12SAMPLE, and >> denoting an arithmetic shift)
    ;
    ;   R = range_limit[Y + ((FIX(1.40200) * Cr + ONE_HALF) >> 16)]
    ;   G = range_limit[Y + ((-FIX(0.34414) * Cb - FIX(0.71414) * Cr +
    ;                         ONE_HALF) >> 16)]
    ;   B = range_limit[Y + ((FIX(1.77200) * Cb + ONE_HALF) >> 16)]
    ;
    ; using tables (see build_ycc_rgb_table() in jdcolor.c.)  FIX(1.40200),
    ; FIX(0.71414), and FIX(1.77200) do not fit in 16 bits, so this
    ; implementation subtracts multiples of 2^16 from them, which yields the
    ; same results:
    ;
    ;   R = Y + Cr + ((26345 * Cr + ONE_HALF) >> 16)
    ;   G = Y - Cr + ((-22554 * Cb + 18734 * Cr + ONE_HALF) >> 16)
    ;   B = Y + 2 * Cb + ((-14942 * Cb + ONE_HALF) >> 16)
    ;
    ; The last term of R is computed using vpmaddwd with (Cr, 2) pairs and
    ; (26345, 16384) pairs, the last term of G using vpmaddwd with (Cb, Cr)
    ; pairs, and the last term of B using vpmulhrsw with -7471, which computes
    ; (-7471 * Cb + 2^14) >> 15.  The inputs are in the range [0, 4095]
    ; (they are produced by the inverse DCT, which limits its output to that
    ; range, and by upsampling, which preserves it.  Lossless JPEG images,
    ; which are not range-limited, cannot be decompressed with YCbCr-to-RGB
    ; conversion.)  Thus, every value fits in 16 bits before range limiting,
    ; and the 12-bit range limit table (see prepare_range_limit_table() in
    ; jdmaster.c) yields min(max(value, 0), MAXJ12SAMPLE) for every value
    ; that can occur.

    vpunpcklwd  ymm8, ymm2, [rel PW_TWO]
    vpunpckhwd  ymm9, ymm2, [rel PW_TWO]
    vpmaddwd    ymm8, ymm8, [rel PW_F0402_F0250]
    vpmaddwd    ymm9, ymm9, [rel PW_F0402_F0250]
    vpsrad      ymm8, ymm8, SCALEBITS
    vpsrad      ymm9, ymm9, SCALEBITS
    vpackssdw   ymm8, ymm8, ymm9        ; ymm8 = last term of R

    vpunpcklwd  ymm9, ymm1, ymm2
    vpunpckhwd  ymm10, ymm1, ymm2
    vpmaddwd    ymm9, ymm9, [rel PW_MF0344_F0285]
    vpmaddwd    ymm10, ymm10, [rel PW_MF0344_F0285]
    vpaddd      ymm9, ymm9, [rel PD_ONEHALF]
    vpaddd      ymm10, ymm10, [rel PD_ONEHALF]
    vpsrad      ymm9, ymm9, SCALEBITS
    vpsrad      ymm10, ymm10, SCALEBITS
    vpackssdw   ymm9, ymm9, ymm10       ; ymm9 = last term of G

    vpmulhrsw   ymm10, ymm1, [rel PW_MF0228]  ; ymm10 = last term of B

    vpaddw      ymmR, ymm0, ymm2
    vpaddw      ymmR, ymmR, ymm8
    vpsubw      ymmG, ymm0, ymm2
    vpaddw      ymmG, ymmG, ymm9
    vpaddw      ymmB, ymm1, ymm1
    vpaddw      ymmB, ymmB, ymm0
    vpaddw      ymmB, ymmB, ymm10

    vpmaxsw     ymmR, ymmR, [rel PW_ZERO]
    vpminsw     ymmR, ymmR, [rel PW_MAXJ12SAMP]
    vpmaxsw     ymmG, ymmG, [rel PW_ZERO]
    vpminsw     ymmG, ymmG, [rel PW_MAXJ12SAMP]
    vpmaxsw     ymmB, ymmB, [rel PW_ZERO]
    vpminsw     ymmB, ymmB, [rel PW_MAXJ12SAMP]

%if RGB_PIXELSIZE == 3
    INTERLEAVE3 rdi
%else
    vmovdqa     ymmX, [rel PW_MAXJ12SAMP]  ; alpha = MAXJ12SAMPLE
    INTERLEAVE4 rdi
%endif

    add         r8, 16 * SIZEOF_J12SAMPLE
    add         r9, 16 * SIZEOF_J12SAMPLE
    add         rdx, 16 * SIZEOF_J12SAMPLE
    add         rdi, 16 * PIXEL_BYTES
    sub         rcx, byte 16
    cmp         rcx, byte 16
    jae         near .columnloop
    test        rcx, rcx
    jz          short .rowdone

.tail:
    ; Convert 16 pixels into the tail buffer, and copy the first 1-15 of them
    ; to the output row (see .rowdone.)
    imul        eax, ecx, PIXEL_BYTES   ; eax = number of bytes to copy
    push        rdi
    lea         rdi, [r15 - TAIL_BYTES]
    mov         ecx, 16
    jmp         near .columnloop

.rowdone:
    test        eax, eax
    jz          short .nextrow
    pop         rdi
    lea         rsi, [r15 - TAIL_BYTES]
    mov         ecx, eax
    rep movsb

.nextrow:
    add         r12d, byte 1
    add         r13, byte SIZEOF_J12SAMPROW
    dec         r14d
    jg          near .rowloop

.return:
    vzeroupper
    UNCOLLECT_ARGS 5
    POP_XMM     3
    lea         rsp, [rbp - 8]
    pop         r15
    pop         rbp
    ret

; For some reason, the OS X linker does not honor the request to align the
; segment unless we do this.
    align       32
