#!/bin/bash
# Benchmark a 12-bit SIMD module with a WITH_PROFILE build of TJBench (C vs.
# SIMD, using JSIMD_FORCENONE=1) and with the corresponding microbenchmark.
#
# Usage: bench.sh <quant|dsample> <image.ppm>...
#        bench.sh idct <12-bit image.jpg>...
#
# Environment:
#   TJBENCH  path to tjbench from a -DWITH_PROFILE=1 build  (required)
#   TOOLS    directory containing quant12_bench/dsample12_bench/idct12_bench
#            (required)
#   OUT      output directory                                (default: ./bench-out)
#   CPU      if set, pin to this CPU with taskset (use a performance core)
#   QUALS    JPEG qualities                                  (default: 50 75 95 100)
set -e
KIND=$1; shift
: "${TJBENCH:?set TJBENCH}" "${TOOLS:?set TOOLS}"
OUT=${OUT:-./bench-out}; QUALS=${QUALS:-50 75 95 100}
PIN=""; [ -n "$CPU" ] && PIN="taskset -c $CPU"
mkdir -p "$OUT"
case $KIND in
  quant)   DCTS="int fast";;
  dsample) DCTS="int";;
  idct)
    for img in "$@"; do
      name=$(basename "$img" .jpg)
      for mode in SIMD C; do
        envs=""; [ $mode = C ] && envs="JSIMD_FORCENONE=1"
        env $envs $PIN "$TJBENCH" "$img" -quiet -nowrite -benchtime 10 -warmup 10 \
          -precision 12 > "$OUT/prof.$name.$mode.txt" 2>&1
      done
      for r in 1 2 3; do
        $PIN "$TOOLS/idct12_bench" "$img" 4096 > "$OUT/micro.$name.$r.txt" 2>&1
      done
    done
    echo "results in $OUT"; exit 0;;
  *) echo "unknown kernel $KIND"; exit 1;;
esac
for img in "$@"; do
  name=$(basename "$img" .ppm)
  for q in $QUALS; do for dct in $DCTS; do for mode in SIMD C; do
    envs=""; [ $mode = C ] && envs="JSIMD_FORCENONE=1"
    env $envs $PIN "$TJBENCH" "$img" $q -rgb -quiet -nowrite -componly -benchtime 10 \
      -warmup 10 -subsamp 420 -precision 12 -dct $dct > "$OUT/prof.$name.$q.$dct.$mode.txt" 2>&1
  done; done; done
  if [ $KIND = quant ]; then
    for q in $QUALS; do for dct in islow ifast; do
      $PIN "$TOOLS/quant12_bench" "$img" $q $dct 4096 > "$OUT/micro.$name.$q.$dct.txt" 2>&1
    done; done
  else
    for r in 1 2 3; do
      $PIN "$TOOLS/dsample12_bench" "$img" > "$OUT/micro.$name.$r.txt" 2>&1
    done
  fi
done
echo "results in $OUT"
