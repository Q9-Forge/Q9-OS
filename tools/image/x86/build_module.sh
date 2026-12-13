#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/kernel_x86
src=$1
name=$2
out=$3
modfix=$4
shift 4
mkdir -p "$out"
entry="${Q9X_MODULE_ENTRY:-$src/entry.S}"
layout="$here/flat_module.ld"
if [ -n "${Q9X_PIC_ENTRY:-}" ]; then
    entry=$Q9X_PIC_ENTRY
    layout="$here/driver_pic.ld"
fi
"$CC" --target=i386-unknown-none-elf -march=i386 -I"$here" -I"$kernel" -I"$src" -I"$kernel/tests/modules" -I"$kernel/../kernel_common" \
    -c "$entry" -o "$out/entry.o"
compile() {
"$CC" --target=i386-unknown-none-elf -march=i386 -std=c11 -O2 -ffreestanding -fpie \
    -fvisibility=hidden -fno-jump-tables -fno-stack-protector -mgeneral-regs-only \
    -Wall -Wextra -Werror -I"$repo/include" -I"$kernel" -I"$kernel/../kernel_common" \
    "$@" -c "$source_file" -o "$object"
 }
source_file="$src/$name.c"
object="$out/$name.o"
compile "$@"
extra=""
for source in ${Q9X_EXTRA_SOURCES:-}; do
    source_file="$repo/$source"
    object="$out/$(basename "$source").o"
    compile "$@"
    extra="$extra $(basename "$object")"
done
set -- "$out/entry.o" "$out/$name.o"
for obj in $extra; do set -- "$@" "$out/$obj"; done
"$LD" -m elf_i386 -static --emit-relocs -T "$layout" -o "$out/$name.elf" \
    "$@"
# Only the absolute static-size constant in the PIC module header is safe.
if llvm-readelf -r "$out/$name.elf" | grep -E 'R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) ' | grep -v '^0000002c .*R_386_32 .* static_size$'; then
    echo "$name: non-position-independent relocation" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$out/$name.elf" "$out/$name"
"$modfix" "$out/$name"
