#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/kernel_x86
out=$1
modfix=$2
mkdir -p "$out"
"$CC" --target=i386-unknown-none-elf -march=i386 -I"$kernel" -I"$kernel/tests/modules" \
    -c "$here/entry.S" -o "$out/entry.o"
"$CC" --target=i386-unknown-none-elf -march=i386 -std=c11 -O2 -ffreestanding -fpie \
    -fvisibility=hidden -fno-jump-tables -fno-stack-protector -mgeneral-regs-only \
    -Wall -Wextra -Werror -I"$repo/include" -I"$kernel" -I"$kernel/../kernel_common" \
    -c "$here/scpc.c" -o "$out/scpc.o"
"$LD" -m elf_i386 -static --emit-relocs -T "$here/scpc.ld" -o "$out/scpc.elf" \
    "$out/entry.o" "$out/scpc.o"
if llvm-readelf -r "$out/scpc.elf" | grep -E 'R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) '; then
    echo "scpc: non-position-independent relocation" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$out/scpc.elf" "$out/scpc"
"$modfix" "$out/scpc"
