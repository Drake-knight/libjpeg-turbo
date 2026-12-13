Helper scripts used to verify and benchmark the 12-bit SIMD modules
====================================================================

All scripts take the libjpeg-turbo source directory as an argument and write
their build/output directories under the current directory unless noted.

- extract-flags.py  Extracts the strict compiler flags of the linux-jpeg7 and
                    linux-jpeg8 CI jobs from .github/workflows/build.yml.
- ci-jobs.sh        Replicas of the linux-jpeg7 (strict GCC) and linux-jpeg8
                    (strict Clang 17) CI jobs, including the default,
                    JSIMD_FORCESSE2=1, and JSIMD_FORCENONE=1 ctest runs.  Run it
                    in an environment that matches the GitHub runner (e.g. an
                    ubuntu:26.04 container.)
- i386.sh           32-bit build per BUILDING.md (CFLAGS=-m32) and ctest.
- cross.sh          Cross builds (armhf, ppc64le, riscv64, mips64el, mingw64,
                    mingw32), with ctest run under qemu-user or wine via
                    CMAKE_CROSSCOMPILING_EMULATOR.  The qemu sysroot paths are
                    those of the Debian/Ubuntu cross-compiler packages.
- asmcheck.sh       Assembles the 12-bit modules with NASM 2.10.01, 2.13.03,
                    the system NASM, and Yasm (ELF, Win64, Mach-O) and compares
                    the disassembly (ignoring alignment padding.)
- fuzzbuild.sh      Builds compress12_diff and decompress12_diff (libFuzzer +
                    ASan + UBSan),
                    optionally with a deliberately broken module to verify that
                    mismatches are detected.  Run the fuzzer with -jobs/-workers
                    rather than -fork:  in -fork mode, failing seed inputs are
                    not reported.
- bench.sh          WITH_PROFILE TJBench runs (C vs. SIMD) and the
                    microbenchmark for the quantization, downsampling, forward
                    DCT, or inverse DCT module.  Set CPU to pin the runs to a
                    performance core; the clock of that CPU (min/median/max)
                    and the cpufreq governor are then appended to each output
                    file, so that runs at a reduced clock can be identified.
