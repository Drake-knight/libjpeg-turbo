#!/bin/bash
# Build the 12-bit SIMD test tools against a libjpeg-turbo source tree and
# build directory (static library required).
#
# Usage: build.sh <ljt-source-dir> <ljt-build-dir> <output-dir> [CC] [EXTRA_CFLAGS...]
set -e
SRC=$(cd "$1" && pwd); BUILD=$(cd "$2" && pwd); OUT=$3; CC=${4:-cc}
shift 4 2>/dev/null || shift $#
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
CFLAGS="-O2 -g -Wall -I$SRC/src -I$BUILD $*"
FAILED=0
for t in quant12_test fdct12_bound quant12_bench dsample12_test dsample12_bench idct12_test idct12_bench \
         fdct12_test fdct12_bench color12_test deconv12_test upsample12_test \
         conv12_bench; do
  [ -f "$HERE/$t.c" ] || continue
  if $CC $CFLAGS -o "$OUT/$t" "$HERE/$t.c" "$BUILD/libjpeg.a" -lm; then
    echo "built $OUT/$t"
  else
    echo "FAILED to build $t"; FAILED=1
  fi
done
exit $FAILED
