#!/bin/bash
# Benchmark a 12-bit SIMD module with a WITH_PROFILE build of TJBench (C vs.
# SIMD, using JSIMD_FORCENONE=1) and with the corresponding microbenchmark.
#
# Usage: bench.sh <quant|dsample|fdct> <image.ppm>...
#        bench.sh idct <12-bit image.jpg>...
#
# Environment:
#   TJBENCH  path to tjbench from a -DWITH_PROFILE=1 build  (required)
#   TOOLS    directory containing quant12_bench/dsample12_bench/idct12_bench/
#            fdct12_bench (required)
#   OUT      output directory                                (default: ./bench-out)
#   CPU      if set, pin to this CPU with taskset (use a performance core)
#   QUALS    JPEG qualities                                  (default: 50 75 95 100)
#
# If CPU is set and Linux cpufreq is available, the clock of that CPU is
# sampled every 0.2 s during each run, and a line of the form
#   # clock MHz: min <n> median <n> max <n> (<n> samples), governor <g>
# is appended to the output file of the run.
set -e
KIND=$1; shift
: "${TJBENCH:?set TJBENCH}" "${TOOLS:?set TOOLS}"
OUT=${OUT:-./bench-out}; QUALS=${QUALS:-50 75 95 100}
PIN=""; [ -n "$CPU" ] && PIN="taskset -c $CPU"
FREQ=/sys/devices/system/cpu/cpu$CPU/cpufreq
mkdir -p "$OUT"

# timed <output file> <command...>
timed() {
  local out=$1 sp="" samples
  shift
  if [ -n "$CPU" ] && [ -r $FREQ/scaling_cur_freq ]; then
    samples=$(mktemp)
    ( while true; do cat $FREQ/scaling_cur_freq; sleep 0.2; done ) > "$samples" &
    sp=$!
  fi
  "$@" > "$out" 2>&1 || true
  if [ -n "$sp" ]; then
    kill $sp; wait $sp 2>/dev/null || true
    sort -n "$samples" | awk -v gov="$(cat $FREQ/scaling_governor 2>/dev/null)" \
      '{ a[NR] = $1 } END { printf "# clock MHz: min %d median %d max %d (%d samples), governor %s\n", a[1] / 1000, a[int((NR + 1) / 2)] / 1000, a[NR] / 1000, NR, gov }' \
      >> "$out"
    rm -f "$samples"
  fi
}

case $KIND in
  quant)   DCTS="int fast";;
  dsample) DCTS="int";;
  fdct)    DCTS="int";;
  idct)
    for img in "$@"; do
      name=$(basename "$img" .jpg)
      for mode in SIMD C; do
        envs=""; [ $mode = C ] && envs="JSIMD_FORCENONE=1"
        timed "$OUT/prof.$name.$mode.txt" env $envs $PIN "$TJBENCH" "$img" -quiet -nowrite \
          -benchtime 10 -warmup 10 -precision 12
      done
      for r in 1 2 3; do
        timed "$OUT/micro.$name.$r.txt" $PIN "$TOOLS/idct12_bench" "$img" 4096
      done
    done
    echo "results in $OUT"; exit 0;;
  *) echo "unknown kernel $KIND"; exit 1;;
esac
for img in "$@"; do
  name=$(basename "$img" .ppm)
  for q in $QUALS; do for dct in $DCTS; do for mode in SIMD C; do
    envs=""; [ $mode = C ] && envs="JSIMD_FORCENONE=1"
    timed "$OUT/prof.$name.$q.$dct.$mode.txt" env $envs $PIN "$TJBENCH" "$img" $q -rgb -quiet \
      -nowrite -componly -benchtime 10 -warmup 10 -subsamp 420 -precision 12 -dct $dct
  done; done; done
  case $KIND in
    quant)
      for q in $QUALS; do for dct in islow ifast; do
        timed "$OUT/micro.$name.$q.$dct.txt" $PIN "$TOOLS/quant12_bench" "$img" $q $dct 4096
      done; done;;
    dsample)
      for r in 1 2 3; do
        timed "$OUT/micro.$name.$r.txt" $PIN "$TOOLS/dsample12_bench" "$img"
      done;;
    fdct)
      for r in 1 2 3; do
        timed "$OUT/micro.$name.$r.txt" $PIN "$TOOLS/fdct12_bench" "$img" 4096
      done;;
  esac
done
echo "results in $OUT"
