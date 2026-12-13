#!/bin/bash
# Build libturbojpeg (static) + the differential fuzzers (compress12_diff and
# decompress12_diff) with libFuzzer, ASan, UBSan.
# Usage: fuzzbuild.sh <src> <build> [mutant.asm [kernel-file-name]]
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
SRC=$(cd $1 && pwd); B=$2; MUT=$3; KFILE=${4:-jquanti12-avx2.asm}
if [ -n "$MUT" ]; then
  MUTSRC=$(dirname $B)/$(basename $B)-src; rm -rf $MUTSRC && cp -r $SRC $MUTSRC && cp $MUT $MUTSRC/simd/x86_64/$KFILE && SRC=$MUTSRC
fi
SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined -g -O1"
rm -rf $B && mkdir -p $B && cd $B
cmake -G"Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-17 \
  -DCMAKE_C_FLAGS_RELEASE="$SAN -fsanitize=fuzzer-no-link -DFUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION" -DENABLE_SHARED=0 \
  -DREQUIRE_SIMD=1 $SRC > cmake.log 2>&1
make -j$(nproc) turbojpeg-static > make.log 2>&1
for F in compress12_diff decompress12_diff; do
  clang++-17 $SAN -fsanitize=fuzzer -I$SRC/src $HERE/$F.cc libturbojpeg.a -o $F
done
mkdir -p corpus corpus-jpeg
cp $SRC/testimages/*.ppm $SRC/testimages/*.png $SRC/testimages/*.bmp $SRC/testimages/*.pgm corpus/ 2>/dev/null || true
cp $SRC/testimages/*.jpg corpus-jpeg/ 2>/dev/null || true
echo "built $B/compress12_diff ($(ls corpus | wc -l) seeds) and $B/decompress12_diff ($(ls corpus-jpeg | wc -l) seeds)"
