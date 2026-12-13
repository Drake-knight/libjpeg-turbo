12-bit SIMD Test Tools
======================

These tools verify and benchmark the 12-bit-per-sample SIMD modules.  They
are not part of the libjpeg-turbo build or test suite.

All of them are built against a libjpeg-turbo source tree and build
directory (static library required):

    tools12/build.sh <ljt-source-dir> <ljt-build-dir> <output-dir> [CC] [CFLAGS...]

Windows (MinGW-w64, run under wine or on Windows):

    tools12/build.sh <src> <mingw-build-dir> <out> x86_64-w64-mingw32-gcc -static


quant12_test
------------

Bit-exactness test for `jsimd12_quantize_avx2()` against the library's own C
`quantize()` (jcdctmgr.c is compiled into the test for 12-bit data
precision):

- divisor tables from the library's own `start_pass_fdctmgr()` for every
  quality 1..100, islow and ifast, with random and worst-case coefficients
- every quotient boundary (t = n * q - 1, n * q) for every divisor q in
  [1, 2^20) and |x| < 2^22, in all four rounding modes and with FTZ/DAZ
- unaligned buffers, guard words, and a check that the inputs are not modified

`quant12_test quick` tests every 97th divisor above 4096 and only the default
rounding mode.


fdct12_bound
------------

Searches for the largest output magnitude of the library's 12-bit islow and
ifast forward DCTs, for inputs in [-34816, 30719], and fails if it exceeds the
bounds documented in simd/x86_64/jquanti12-avx2.asm.


quant12_bench, dsample12_bench, idct12_bench, fdct12_bench
----------------------------------------------------------

Microbenchmarks of the C implementations vs. the SIMD modules on real data:

    quant12_bench <image.ppm> <quality> <islow|ifast> [pool_blocks]
    dsample12_bench <image.ppm>
    idct12_bench <12-bit.jpg> [pool_blocks]
    fdct12_bench <image.ppm> [pool_blocks]

Unlike a WITH_PROFILE build of the library, which reads the clock around every
64-coefficient block, it reads the clock once per pass over the block pool.
It also reports the cost of one such clock read.


idct12_test
-----------

Bit-exactness test for the 12-bit accurate integer IDCT.  A decompressor is
started on a real 12-bit JPEG image (so the real 12-bit range limit table is
used), and each block is processed by `jpeg12_idct_islow()`, by the library's
SIMD wrapper (`jsimd12_idct_islow()`, which falls back to C for out-of-range
blocks), and by the SIMD module itself.  It checks that the wrapper matches C
for every block, that the SIMD module accepts a block if and only if every
dequantized coefficient is within +/-32767 (and then matches C), that it
stores nothing when it declines a block, and that no sample outside the 8x8
output region is modified.  Cases include the library's quantization tables
for every quality, all extreme sign patterns at the acceptance threshold, the
C implementation's zero-AC shortcut patterns, huge (corrupt) coefficients, and
real coefficient blocks from 12-bit JPEG files:

    idct12_test <12-bit.jpg> [<8-bit.jpg>] [<12-bit.jpg> ...]

An 8-bit JPEG image checks that the SIMD dispatcher declines the 8-bit to
12-bit (scaling factor 16) decompression mode.


fdct12_test
-----------

Bit-exactness test for the 12-bit accurate integer forward DCT.  Each block is
processed by `jpeg12_fdct_islow()`, by the library's SIMD wrapper (the method
returned by `jsimd12_set_fdct_islow()`, which falls back to C for out-of-range
blocks), and by the SIMD module itself.  It checks that the wrapper matches C
for every block, that the SIMD module accepts a block if and only if every
|input| is <= 2216 (and then matches C), that it stores nothing when it
declines a block, and that it modifies nothing around the block (aligned and
misaligned).  Cases include constant blocks, blocks whose signs match the
weights of each DCT output at magnitudes around the acceptance threshold
(including the block that attains the 32-bit overflow bound at 2217), single
threshold values in every position, random blocks, and real blocks from PPM
images (scaled to 12 bits and, for 16-bit images, unscaled, i.e. not
range-limited):

    fdct12_test [image.ppm ...]


color12_test
------------

Bit-exactness test for the 12-bit RGB-to-YCbCr color converters.  Two
compressors are started with 12-bit data precision, one with the SIMD
extensions and one with JSIMD_FORCENONE=1, and their color converters are
applied to the same rows for every RGB pixel format.  It checks that every
output sample matches C, that the SIMD implementation modifies nothing beyond
the end of each output row rounded up to 16 samples, and that it reads nothing
beyond the end of each input row (each input row ends at a page boundary
followed by an inaccessible page, so an over-read crashes the program.)  Inputs
include out-of-range 16-bit samples, every 12-bit value of each channel, and
random data, for widths 1-130 and several larger widths:

    color12_test


deconv12_test
-------------

Bit-exactness test for the 12-bit YCbCr-to-RGB color converters.  Two
decompressors are started on a 12-bit JPEG image, one with the SIMD extensions
and one with JSIMD_FORCENONE=1, and their color converters are applied to the
same component rows for every RGB pixel format.  It checks that every output
sample matches C and that the SIMD implementation writes nothing beyond the
end of each output row (each output row ends at a page boundary followed by an
inaccessible page, so an overrun crashes the program.)  Inputs include every
(Cb, Cr) pair (in three pixel formats), extreme values, and random data, for
widths 1-130 and several larger widths:

    deconv12_test


upsample12_test
---------------

Bit-exactness test for the 12-bit h2v2 fancy upsampler.  The library's SIMD
wrapper is compared with a copy of the 12-bit instance of
`h2v2_fancy_upsample()` (which is static in jdsample.c.)  It checks that the
output matches C, that no input row is modified, that no input sample beyond
the row width rounded up to 16 is read, and that no output sample beyond twice
that width is written (each row ends at a page boundary followed by an
inaccessible page, so an over-read or overrun crashes the program.)  Inputs
include all-4095 blocks, extreme values, and random data, for widths 3-200 and
several larger widths, with max_v_samp_factor 2 and 4 and aliased context
rows:

    upsample12_test


dsample12_test
--------------

Bit-exactness test for the 12-bit h2v2 downsampler against the C
`h2v2_downsample()` (output rows, extended input rows, and guard samples), for
widths 1..520 and several large widths, several sampling factors and row
offsets, and 12-bit, 16-bit, extreme, and constant input data.


win64abi_test
-------------

Checks that the 12-bit SIMD modules preserve the Win64 callee-saved registers.
win64abi.asm calls each module with known values in xmm6-xmm15, rbx, rbp,
rdi, rsi, and r12-r15 (using the Win64 calling convention, including stack
arguments and shadow space) and records those registers after the call.
Build it with MinGW-w64 and run it on Windows or under wine:

    nasm -fwin64 tools12/win64abi.asm -o win64abi.obj
    x86_64-w64-mingw32-gcc -O2 -I<src>/src -I<mingw-build> -static \
      tools12/win64abi_test.c win64abi.obj <mingw-build>/libjpeg.a \
      -o win64abi_test.exe


compress12_diff
---------------

libFuzzer differential fuzzers (decompress12_diff is derived from
fuzz/decompress.cc and decompresses fuzzed JPEG images to 12-bit samples,
which exercises the IDCT fallback for out-of-range coefficients.)
compress12_diff is derived from fuzz/compress12.cc.  Every input is
compressed by two TurboJPEG instances, one with SIMD and one with
`JSIMD_FORCENONE=1`, and the program aborts if the JPEG images differ.  The
library must be built with `-fsanitize=fuzzer-no-link` and
`-DFUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION`:

    clang++ -fsanitize=fuzzer,address,undefined -I<src>/src \
      tools12/compress12_diff.cc <build>/libturbojpeg.a -o compress12_diff
