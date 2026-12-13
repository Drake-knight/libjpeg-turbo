;
; win64abi.asm - call a function with known values in all Win64 callee-saved
;                registers and record those registers after the call
;
; Copyright (C) 2026, Vishal Jakhar.
; For conditions of distribution and use, see the accompanying README.ijg
; file.
;
; Assemble with:  nasm -fwin64 win64abi.asm
;
; int64_t abi_call(void *fn, const int64_t args[6], uint8_t xmm_out[10][16],
;                  uint64_t gpr_out[8]);
;
; Loads distinct patterns into xmm6-xmm15 and rbx, rbp, rdi, rsi, r12-r15,
; calls fn(args[0], ..., args[5]) using the Win64 calling convention (4
; register arguments, 2 stack arguments, 32-byte shadow space, 16-byte-aligned
; stack), stores the values of those registers after the call into xmm_out and
; gpr_out (in the order rbx, rbp, rdi, rsi, r12, r13, r14, r15), and returns
; fn's return value.  The caller's registers are preserved.

    default rel

    section .rdata align=16
global abi_xmm_pattern, abi_gpr_pattern
abi_xmm_pattern:
%assign i 6
%rep 10
    dq  0x0123456789ABCD00 + i, 0xFEDCBA9876543200 + i
%assign i i + 1
%endrep
abi_gpr_pattern:
    dq  0x1111111111111111, 0x2222222222222222, 0x3333333333333333
    dq  0x4444444444444444, 0x5555555555555555, 0x6666666666666666
    dq  0x7777777777777777, 0x0888888888888888

    section .text
global abi_call

; Stack layout after the prologue (rsp is 16-byte-aligned):
;   [rsp +   0 ..  31]  shadow space for fn
;   [rsp +  32 ..  47]  stack arguments 5 and 6
;   [rsp +  48 .. 207]  caller's xmm6-xmm15
;   [rsp + 208]         fn
;   [rsp + 216]         xmm_out
;   [rsp + 224]         gpr_out

abi_call:
    push        rbx
    push        rbp
    push        rdi
    push        rsi
    push        r12
    push        r13
    push        r14
    push        r15
    sub         rsp, 232

%assign i 6
%rep 10
    movdqu      [rsp + 48 + (i - 6) * 16], xmm %+ i
%assign i i + 1
%endrep
    mov         [rsp + 208], rcx
    mov         [rsp + 216], r8
    mov         [rsp + 224], r9

    mov         r10, rdx                ; args
    mov         rax, [r10 + 32]
    mov         [rsp + 32], rax
    mov         rax, [r10 + 40]
    mov         [rsp + 40], rax

%assign i 6
%rep 10
    movdqu      xmm %+ i, [abi_xmm_pattern + (i - 6) * 16]
%assign i i + 1
%endrep
    mov         rbx, [abi_gpr_pattern + 0 * 8]
    mov         rbp, [abi_gpr_pattern + 1 * 8]
    mov         rdi, [abi_gpr_pattern + 2 * 8]
    mov         rsi, [abi_gpr_pattern + 3 * 8]
    mov         r12, [abi_gpr_pattern + 4 * 8]
    mov         r13, [abi_gpr_pattern + 5 * 8]
    mov         r14, [abi_gpr_pattern + 6 * 8]
    mov         r15, [abi_gpr_pattern + 7 * 8]

    mov         rcx, [r10 + 0]
    mov         rdx, [r10 + 8]
    mov         r8, [r10 + 16]
    mov         r9, [r10 + 24]
    call        [rsp + 208]

    mov         r11, rax                ; fn's return value
    mov         rax, [rsp + 216]
%assign i 6
%rep 10
    movdqu      [rax + (i - 6) * 16], xmm %+ i
%assign i i + 1
%endrep
    mov         rax, [rsp + 224]
    mov         [rax + 0 * 8], rbx
    mov         [rax + 1 * 8], rbp
    mov         [rax + 2 * 8], rdi
    mov         [rax + 3 * 8], rsi
    mov         [rax + 4 * 8], r12
    mov         [rax + 5 * 8], r13
    mov         [rax + 6 * 8], r14
    mov         [rax + 7 * 8], r15

%assign i 6
%rep 10
    movdqu      xmm %+ i, [rsp + 48 + (i - 6) * 16]
%assign i i + 1
%endrep
    mov         rax, r11
    add         rsp, 232
    pop         r15
    pop         r14
    pop         r13
    pop         r12
    pop         rsi
    pop         rdi
    pop         rbp
    pop         rbx
    ret
