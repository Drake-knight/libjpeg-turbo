#!/bin/bash
# (For modules with several functions, FN is the first function in the file,
# and every instruction from there to the end of the file is compared.)
# Assemble jquanti12-avx2.asm with several assemblers/object formats and
# compare the disassembled instruction sequences.
#
# Usage: asmcheck.sh <ljt-source-dir>   (ASMDIR = work directory, default ./asm-work)
# Requires curl, make, a C compiler, yasm, binutils (and binutils-mingw-w64 for win64.)
set -e
LJT=$(cd $1 && pwd)
ASMDIR=$(mkdir -p ${ASMDIR:-./asm-work} && cd ${ASMDIR:-./asm-work} && pwd); cd $ASMDIR
for v in 2.10.01 2.13.03; do
  if [ ! -x $ASMDIR/nasm-$v/nasm ]; then
    curl -fsSL -o nasm-$v.tar.gz https://www.nasm.us/pub/nasm/releasebuilds/$v/nasm-$v.tar.gz
    tar xzf nasm-$v.tar.gz && (cd nasm-$v && ./configure -q CC="${CC:-cc} -std=gnu99" >/dev/null 2>&1 && make -j8 nasm CFLAGS="-O2 -fwrapv -fno-common -Wno-error" >/dev/null 2>&1)
  fi
done
SRC=$LJT/simd
for K in jquanti12 jcsample12 jidctint12 jfdctint12 jccolor12 jdcolor12 jdsample12; do F=$SRC/x86_64/$K-avx2.asm; case $K in jquanti12) FN=jsimd12_quantize_avx2;; jcsample12) FN=jsimd12_h2v2_downsample_avx2;; jidctint12) FN=jsimd12_idct_islow_avx2;; jfdctint12) FN=jsimd12_fdct_islow_avx2;; jccolor12) FN=jsimd12_rgb_ycc_convert_avx2;; jdcolor12) FN=jsimd12_ycc_rgb_convert_avx2;; jdsample12) FN=jsimd12_h2v2_fancy_upsample_avx2;; esac; echo "== $K-avx2.asm"
I="-I$SRC/nasm/ -I$SRC/x86_64/"
declare -A FMT=( [elf64]="-felf64 -DELF -D__x86_64__ -DPIC -DSIZEOF_LONG=8"
                 [win64]="-fwin64 -DWIN64 -D__x86_64__ -DSIZEOF_LONG=4"
                 [macho64]="-fmacho64 -DMACHO -D__x86_64__ -DPIC -DSIZEOF_LONG=8" )
for fmt in elf64 win64 macho64; do
  for asm in "nasm-system:nasm" "nasm-2.13.03:$ASMDIR/nasm-2.13.03/nasm" "nasm-2.10.01:$ASMDIR/nasm-2.10.01/nasm" "yasm-$(yasm --version | head -1 | cut -d' ' -f2):yasm"; do
    name=${asm%%:*}; bin=${asm#*:}
    out=$ASMDIR/$K-$fmt-$name.o
    if $bin ${FMT[$fmt]} $I $F -o $out 2>$ASMDIR/err.txt; then
      case $fmt in win64) dis="x86_64-w64-mingw32-objdump";; *) dis="objdump";; esac
      $dis -d --no-show-raw-insn $out 2>/dev/null | sed -n "/<$FN>:/,\$p; /<_$FN>:/,\$p" | awk -F'\t' 'NF>=2 {print $2}' | grep -v -E '^(nop|data16|cs nopw|nopw|nopl|xchg +%ax,%ax)' | sed 's/ *#.*//; s/ <[^>]*>//; s/0x[0-9a-f]*(%rip)/REL(%rip)/' > $ASMDIR/$K-$fmt-$name.dis
      n=$(wc -l < $ASMDIR/$K-$fmt-$name.dis)
      ref=$ASMDIR/$K-$fmt-nasm-system.dis
      cmpres=$( [ "$name" = nasm-system ] && echo reference || (diff -q $ref $ASMDIR/$K-$fmt-$name.dis >/dev/null && echo "identical to nasm-system" || echo "DIFFERS from nasm-system") )
      printf "  %-8s %-14s OK  %3d instructions  %s\n" $fmt $name $n "$cmpres"
    else
      printf "  %-8s %-14s FAILED: %s\n" $fmt $name "$(head -2 $ASMDIR/err.txt | tr '\n' ' ')"
    fi
  done
done
done
