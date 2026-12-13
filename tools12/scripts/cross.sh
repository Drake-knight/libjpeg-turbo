#!/bin/bash
# Cross-build libjpeg-turbo for TARGET from SRC, run ctest + simdcoverage under
# qemu-user / wine via CMAKE_CROSSCOMPILING_EMULATOR.
# Usage: cross.sh <armhf|ppc64le|riscv64|mips64el|mingw64|mingw32> <ljt-source-dir> <tag>
# (BUILDROOT = parent of the build directory, default: current directory)
TARGET=$1; SRC=$(cd $2 && pwd); TAG=$3
B=${BUILDROOT:-$PWD}/build-x-$TARGET-$TAG; rm -rf $B; mkdir -p $B; cd $B
COMMON="-DREQUIRE_SIMD=1 -DENABLE_SHARED=0 -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/ljt"
case $TARGET in
  armhf)   X="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm -DCMAKE_C_COMPILER=arm-linux-gnueabihf-gcc"
           EMU="qemu-arm;-L;/usr/arm-linux-gnueabihf";;
  ppc64le) X="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=ppc64le -DCMAKE_C_COMPILER=powerpc64le-linux-gnu-gcc"
           EMU="qemu-ppc64le;-L;/usr/powerpc64le-linux-gnu";;
  riscv64) X="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=riscv64 -DCMAKE_C_COMPILER=riscv64-linux-gnu-gcc"
           EMU="qemu-riscv64;-L;/usr/riscv64-linux-gnu";;
  mips64el) X="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=mips64el -DCMAKE_C_COMPILER=mips64el-linux-gnuabi64-gcc -DCMAKE_C_FLAGS=-march=loongson3a"
           EMU="qemu-mips64el;-cpu;Loongson-3A1000;-L;/usr/mips64el-linux-gnuabi64";;
  mingw64) X="-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=AMD64 -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_EXE_LINKER_FLAGS=-static"
           EMU="wine";;
  mingw32) X="-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=X86 -DCMAKE_C_COMPILER=i686-w64-mingw32-gcc -DCMAKE_RC_COMPILER=i686-w64-mingw32-windres -DCMAKE_EXE_LINKER_FLAGS=-static"
           EMU="";;
esac
cmake -G"Unix Makefiles" $COMMON $X ${EMU:+-DCMAKE_CROSSCOMPILING_EMULATOR="$EMU"} $SRC > cmake.log 2>&1 || { echo "  CMAKE FAILED"; tail -15 cmake.log; exit 1; }
echo "  $(grep -E 'bit build' cmake.log | sed 's/-- //') | $(grep 'SIMD extensions:' cmake.log | sed 's/-- //') | WITH_SIMD12: $(grep -q '^#define WITH_SIMD12' jconfigint.h && echo yes || echo no)"
make -j$(nproc) > make.log 2>&1 || { echo "  MAKE FAILED"; grep -E -B1 -A4 "error" make.log | head -30; exit 1; }
echo "  make: OK, $(grep -c 'warning:' make.log) warnings; dispatcher objects: $(cd simd/CMakeFiles/simd.dir && find . -name 'jsimd*.o' | sed 's|^\./||' | sort | xargs)"
[ -z "$EMU" ] && { echo "  (build only: no emulator)"; exit 0; }
EMUCMD=${EMU//;/ }
export WINEDEBUG=-all
T=$(ls simd/simdcoverage* 2>/dev/null | grep -v '\.' ; ls simd/simdcoverage*.exe 2>/dev/null)
for t in $T; do echo "  $(basename $t): $($EMUCMD ./$t 2>/dev/null | awk '{print $3}' | sort | uniq -c | xargs)"; done
R=$(ctest -j$(nproc) 2>&1); echo "  ctest: $(echo "$R" | grep 'tests passed')"
echo "$R" | sed -n '/The following tests FAILED:/,$p' | grep -E '^\s+[0-9]+ - ' | sed -E 's/^\s*[0-9]+ - //' | sort > failed.txt
