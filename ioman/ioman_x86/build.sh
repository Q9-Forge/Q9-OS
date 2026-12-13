#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the x86 I/O manager module build/ioman with clang as position-independent
#               code, checks that the linked image holds no absolute relocations and finishes the
#               module header with q9x86_modfix.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version                                                          | cla
# 26-11-26| 0.11| Source q9ioman_x86_alias.c (alias list)                                  | afoe
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment: CC (clang), LD (ld.lld), HOSTCC (cc), OUT (default ./build)
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
kernel=$repo/kernel/kernel_x86
common=$repo/ioman/ioman_common
OUT=${OUT:-$here/build}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
[ -d /opt/homebrew/opt/llvm/bin ] && PATH="$PATH:/opt/homebrew/opt/llvm/bin"
CC=${CC:-clang}
LD=${LD:-ld.lld}
HOSTCC=${HOSTCC:-cc}
mkdir -p "$OUT"

target="--target=i386-unknown-none-elf -march=i386"
cflags="$target -std=c11 -O2 -ffreestanding -fpie -fvisibility=hidden -fno-jump-tables \
-fno-stack-protector -fno-asynchronous-unwind-tables -fno-strict-aliasing -mgeneral-regs-only \
-Wall -Wextra -Werror -I$here -I$common -I$repo/include -I$kernel -I$kernel/../kernel_common -I$kernel/port"

objs=""
"$CC" $target -I"$here" -I"$common" -I"$repo/include" -c "$here/q9ioman_x86_entry.S" -o "$OUT/entry.o"
objs="$OUT/entry.o"
for f in q9ioman q9ioman_dev q9ioman_alias; do
    "$CC" $cflags -c "$common/$f.c" -o "$OUT/$f.o"
    objs="$objs $OUT/$f.o"
done

# Link once as ELF with relocations kept: the module must not contain absolute addresses.
"$LD" -m elf_i386 -static -T "$here/q9ioman_x86.ld" --emit-relocs -o "$OUT/ioman.elf" $objs
if llvm-readelf -r "$OUT/ioman.elf" | grep -E "R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) " ; then
    echo "q9ioman_x86: absolute relocations or GOT entries found (see above); the module would not be position independent" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$OUT/ioman.elf" "$OUT/ioman"

# Host tool from the kernel that sets size and parity and checks the module.
if [ ! -x "$OUT/q9x86_modfix" ]; then
    "$HOSTCC" -std=c11 -DQ9X_HOSTED -I"$kernel" -I"$kernel/../kernel_common" "$kernel/../kernel_common/modfix.c" "$kernel/../kernel_common/q9k_module.c" \
        -o "$OUT/q9x86_modfix"
fi
"$OUT/q9x86_modfix" "$OUT/ioman"
