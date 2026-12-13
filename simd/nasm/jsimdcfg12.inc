;
; jsimdcfg12.inc - data types used by the 12-bit-per-sample SIMD extensions
;
; Copyright (C) 2026, Vishal Jakhar.
;
; For conditions of distribution and use, see copyright notice in jsimdext.inc
;
; Unlike jsimdcfg.inc, this file is not generated from a C header, because the
; size of the 12-bit DCTELEM type (JLONG, which is a long) depends on the
; target platform:  4 bytes with LLP64 (Win64) and ILP32 (x32) and 8 bytes with
; LP64 (Linux, macOS, Cygwin, etc.)  The build system passes the size of long,
; as determined by CMake, in SIZEOF_LONG.  (It cannot be derived from the
; object format, because Cygwin uses the Win64 calling convention with LP64.)
;
; Each 12-bit SIMD module that depends on the size of a platform-dependent type
; records the size with which it was assembled at the beginning of its
; constant table, and the SIMD dispatcher checks that size against the C
; compiler's notion of it.

%ifndef SIZEOF_LONG
%error "SIZEOF_LONG must be defined"
%define SIZEOF_LONG  8          ; suppress further errors
%endif

%define J12SAMPLE                 word          ; short
%define SIZEOF_J12SAMPLE          SIZEOF_WORD   ; sizeof(J12SAMPLE)

%define J12SAMPROW                POINTER       ; J12SAMPLE * (jpeglib.h)
%define J12SAMPARRAY              POINTER       ; J12SAMPROW * (jpeglib.h)
%define J12SAMPIMAGE              POINTER       ; J12SAMPARRAY * (jpeglib.h)
%define SIZEOF_J12SAMPROW         SIZEOF_POINTER  ; sizeof(J12SAMPROW)
%define SIZEOF_J12SAMPARRAY       SIZEOF_POINTER  ; sizeof(J12SAMPARRAY)

%define MAXJ12SAMPLE              4095          ; jmorecfg.h
%define CENTERJ12SAMPLE           2048          ; jmorecfg.h

; -- jdct.h (12-bit data precision)

%if SIZEOF_LONG == 8
%define DCTELEM12                 qword         ; JLONG
%elif SIZEOF_LONG == 4
%define DCTELEM12                 dword         ; JLONG
%else
%error "Unsupported value of SIZEOF_LONG"
%endif
%define SIZEOF_DCTELEM12          SIZEOF_LONG   ; sizeof(DCTELEM)

%define ISLOW_MULT_TYPE12         dword         ; int
%define SIZEOF_ISLOW_MULT_TYPE12  SIZEOF_DWORD  ; sizeof(ISLOW_MULT_TYPE)
