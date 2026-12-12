#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/kernel_x86
src=$1
name=$2
out=$3
modfix=$4
mkdir -p "$out"
"$CC" --target=i386-unknown-none-elf -march=i386 -I"$kernel" -I"$kernel/tests/modules" -I"$kernel/../kernel_common" \
    -c "$src/entry.S" -o "$out/entry.o"
"$CC" --target=i386-unknown-none-elf -march=i386 -std=c11 -O2 -ffreestanding -fpie \
    -fvisibility=hidden -fno-jump-tables -fno-stack-protector -mgeneral-regs-only \
    -Wall -Wextra -Werror -I"$repo/include" -I"$kernel" -I"$kernel/../kernel_common" \
    -c "$src/$name.c" -o "$out/$name.o"
"$LD" -m elf_i386 -static --emit-relocs -T "$here/flat_module.ld" -o "$out/$name.elf" \
    "$out/entry.o" "$out/$name.o"
if llvm-readelf -r "$out/$name.elf" | grep -E 'R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) '; then
    echo "$name: non-position-independent relocation" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$out/$name.elf" "$out/$name"
"$modfix" "$out/$name"
