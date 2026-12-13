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


quant12_bench
-------------

Microbenchmark of C `quantize()` vs. `jsimd12_quantize_avx2()` on real DCT
blocks from a PPM image:

    quant12_bench <image.ppm> <quality> <islow|ifast> [pool_blocks]

Unlike a WITH_PROFILE build of the library, which reads the clock around every
64-coefficient block, it reads the clock once per pass over the block pool.
It also reports the cost of one such clock read.


compress12_diff
---------------

libFuzzer differential fuzzer derived from fuzz/compress12.cc.  Every input is
compressed by two TurboJPEG instances, one with SIMD and one with
`JSIMD_FORCENONE=1`, and the program aborts if the JPEG images differ.  The
library must be built with `-fsanitize=fuzzer-no-link` and
`-DFUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION`:

    clang++ -fsanitize=fuzzer,address,undefined -I<src>/src \
      tools12/compress12_diff.cc <build>/libturbojpeg.a -o compress12_diff
