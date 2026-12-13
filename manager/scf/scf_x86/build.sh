#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the x86 SCF file manager module build/scf with clang as position-independent
#               code, checks that the linked image holds no absolute relocations or GOT entries,
#               and finishes the module header with q9x86_modfix.
# Owner:        gud / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment: CC (clang), LD (ld.lld), HOSTCC (cc), OUT (default ./build)
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/ports/x86
common=$repo/manager/scf/scf_common
OUT=${OUT:-$here/build}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
[ -d /opt/homebrew/opt/llvm/bin ] && PATH="$PATH:/opt/homebrew/opt/llvm/bin"
if [ -n "${CC:-}" ]; then
    cc=$CC
elif [ "$(uname -s)" = Darwin ]; then
    cc=$(xcrun --find clang)
else
    cc=clang
fi
LD=${LD:-ld.lld}
HOSTCC=${HOSTCC:-cc}
mkdir -p "$OUT"

target="--target=i386-unknown-none-elf -march=i386"
cflags="$target -std=c11 -O2 -ffreestanding -fpie -fvisibility=hidden -fno-jump-tables \
-fno-stack-protector -fno-asynchronous-unwind-tables -fno-strict-aliasing -mgeneral-regs-only \
-Wall -Wextra -Werror -I$here -I$common -I$repo/include -I$kernel -I$repo/kernel/core -I$repo/kernel/paramblock"

"$cc" $target -I"$here" -I"$common" -I"$repo/include" -c "$here/q9scf_x86_entry.S" -o "$OUT/entry.o"
"$cc" $cflags -c "$common/q9scf.c" -o "$OUT/q9scf.o"

"$LD" -m elf_i386 -static -T "$here/q9scf_x86.ld" --emit-relocs \
    -o "$OUT/scf.elf" "$OUT/entry.o" "$OUT/q9scf.o"
if llvm-readelf -r "$OUT/scf.elf" | grep -E "R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) " ; then
    echo "q9scf_x86: absolute relocations or GOT entries found" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$OUT/scf.elf" "$OUT/scf"

if [ ! -x "$OUT/q9x86_modfix" ]; then
    "$HOSTCC" -std=c11 -DQ9X_HOSTED -I"$kernel" -I"$repo/kernel/core" -I"$repo/kernel/paramblock" "$repo/tools/q9build/modfix.c" "$repo/kernel/core/q9k_module.c" \
        -o "$OUT/q9x86_modfix"
fi
"$OUT/q9x86_modfix" "$OUT/scf"
