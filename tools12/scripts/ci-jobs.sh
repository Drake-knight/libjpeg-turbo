#!/bin/bash
# Replicas of the "linux-jpeg7" (strict GCC) and "linux-jpeg8" (strict Clang 17)
# jobs in .github/workflows/build.yml (run them in an environment matching the
# GitHub runner, e.g. an ubuntu:26.04 container with GCC 15 and clang-17.)
# Flags are extracted verbatim from build.yml with extract-flags.py.
#
# Usage: ci-jobs.sh <linux-jpeg7|linux-jpeg8> <ljt-source-dir> <flags-dir> [build-dir]
set -e
JOB=$1; SRC=$(cd $2 && pwd); FLAGS=$(cd $3 && pwd); B=${4:-$PWD/build-$JOB}
export CTEST_OUTPUT_ON_FAILURE=1
NUMCPUS=`grep -c '^processor' /proc/cpuinfo`
rm -rf $B && mkdir -p $B && cd $B
if [ $JOB = linux-jpeg7 ]; then
  cmake -G"Unix Makefiles" -DWITH_JPEG7=1 \
    -DCMAKE_C_FLAGS="$(cat $FLAGS/linux-jpeg7.flags)" \
    -DWITH_SYSTEM_ZLIB=1 -DWITH_JNA=/usr/share/java/jna.jar \
    -DFLOATTEST12=fp-contract $SRC > cmake.log 2>&1
  RECONF="-DFLOATTEST8=fp-contract"
else
  cmake -G"Unix Makefiles" -DWITH_JPEG8=1 \
    -DCMAKE_C_FLAGS="$(cat $FLAGS/linux-jpeg8.flags)" \
    -DCMAKE_C_COMPILER=clang-17 \
    -DWITH_SYSTEM_SPNG=1 -DWITH_JNA=/usr/share/java/jna.jar $SRC > cmake.log 2>&1
  RECONF="-DFLOATTEST8=no-fp-contract"
fi
grep -E "SIMD extensions|C_COMPILER|bit build" cmake.log | sed 's/^/  /'
make -j$NUMCPUS --load-average=$NUMCPUS > make.log 2>&1 || { grep -E -B2 -A6 "error|warning" make.log | head -60; exit 1; }
echo "  make: OK, -Werror build, $(grep -c -E 'warning:' make.log) warnings"
echo "  ctest (default):   $(ctest -j$NUMCPUS 2>&1 | grep -E "tests passed|\(Failed\)" | sed "s/^\t/      /")"
echo "  ctest (FORCESSE2): $(JSIMD_FORCESSE2=1 ctest -j$NUMCPUS 2>&1 | grep -E "tests passed|\(Failed\)" | sed "s/^\t/      /")"
cmake $RECONF $SRC > /dev/null
echo "  ctest (FORCENONE): $(JSIMD_FORCENONE=1 ctest -j$NUMCPUS 2>&1 | grep -E "tests passed|\(Failed\)" | sed "s/^\t/      /")"
echo "  simdcoverage12:    $(./simd/simdcoverage12 | awk '{print $3}' | sort | uniq -c | xargs)"
