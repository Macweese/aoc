#!/bin/sh
# Build the Windows executables (MinGW) and the Linux test binaries. Output: ./build
set -e
cd "$(dirname "$0")"/..
mkdir -p build
for p in 1 2; do
  for v in "" AVX512; do
    [ $p = 2 ] && [ -n "$v" ] && continue
    tag=Part$p${v:+_avx512}; def=${v:+-D$v}
    nasm -f win64 $def 2026/DAY02/asm/Part$p.asm -o build/$tag.obj
    x86_64-w64-mingw32-gcc -nostartfiles -nostdlib -s -Wl,-e,main \
        -Wl,--disable-dynamicbase,--disable-high-entropy-va -o build/$tag.exe build/$tag.obj -lkernel32
    nasm -f elf64 -DLINUX $def 2026/DAY02/asm/Part$p.asm -o build/$tag.o
    ld -o build/${tag}_linux build/$tag.o
  done
done
ls -l build/*.exe
