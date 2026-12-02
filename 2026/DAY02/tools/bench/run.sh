#!/bin/sh
# build every kernel variant as a -DLIB object and run the harness on it
set -e
cd "$(dirname "$0")"
for p in 1 2; do
  for v in AVX2 AVX512; do
    [ $p = 2 ] && [ $v = AVX512 ] && continue
    flag=""; [ $v = AVX512 ] && flag="-DAVX512"
    nasm -f elf64 -DLIB $flag ${EXTRA:-} ../../asm/Part$p.asm -o /tmp/lib$p$v.o
    cc -O2 -DPART=$p bench.c /tmp/lib$p$v.o -o /tmp/bench$p$v
    printf "Part %s %-6s " $p $v
    /tmp/bench$p$v ../../input.txt
  done
done
