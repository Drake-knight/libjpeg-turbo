#!/bin/bash
# 32-bit (i386) build per BUILDING.md "32-bit Build on 64-bit Linux/Unix".
set -e
SRC=$1; B=$2
export CFLAGS=-m32 LDFLAGS=-m32
rm -rf $B && mkdir -p $B && cd $B
cmake -G"Unix Makefiles" -DREQUIRE_SIMD=1 $SRC > cmake.log 2>&1 || { tail -20 cmake.log; exit 1; }
grep -E "bit build|SIMD extensions" cmake.log | sed 's/^/  /'
echo "  jconfigint.h: $(grep -E 'WITH_SIMD12' jconfigint.h | head -1)"
make -j$(nproc) > make.log 2>&1 || { grep -E -A5 "error" make.log | head -30; exit 1; }
echo "  make: OK, $(grep -c 'warning:' make.log) warnings; simd objects: $(cd simd/CMakeFiles/simd.dir && ls *.o 2>/dev/null | grep -v asm | xargs)"
file -b tjbench | cut -d, -f1-2 | sed 's/^/  tjbench: /'
echo "  ctest (default):   $(ctest -j$(nproc) 2>&1 | grep 'tests passed')"
echo "  ctest (FORCESSE2): $(JSIMD_FORCESSE2=1 ctest -j$(nproc) 2>&1 | grep 'tests passed')"
echo "  simdcoverage: $(./simd/simdcoverage | awk '{print $3}' | sort | uniq -c | xargs)"
ls simd/simdcoverage12 >/dev/null 2>&1 && echo "  simdcoverage12: present" || echo "  simdcoverage12: not built"
