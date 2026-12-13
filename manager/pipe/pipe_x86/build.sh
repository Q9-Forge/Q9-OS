#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the x86 pipe file manager module build/pipeman with clang as
#               position-independent code, verifies zero absolute relocations and GOT entries,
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
# 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
#---------+-----+--------------------------------------------------------------------------+------
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/ports/x86
common=$repo/manager/pipe/pipe_common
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

"$cc" $target -I"$here" -I"$common" -I"$repo/include" -c "$here/q9pipe_x86_entry.S" -o "$OUT/entry.o"
"$cc" $cflags -c "$common/pipe.c" -o "$OUT/core.o"
"$cc" $cflags -c "$common/q9pipe.c" -o "$OUT/q9pipe.o"

"$LD" -m elf_i386 -static -T "$here/q9pipe_x86.ld" --emit-relocs \
    -o "$OUT/pipeman.elf" "$OUT/entry.o" "$OUT/q9pipe.o" "$OUT/core.o"
if llvm-readelf -r "$OUT/pipeman.elf" | grep -E "R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) " ; then
    echo "q9pipe_x86: absolute relocations or GOT entries found" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$OUT/pipeman.elf" "$OUT/pipeman"

if [ ! -x "$OUT/q9x86_modfix" ]; then
    "$HOSTCC" -std=c11 -DQ9X_HOSTED -I"$kernel" -I"$repo/kernel/core" -I"$repo/kernel/paramblock" "$repo/tools/q9build/modfix.c" "$repo/kernel/core/q9k_module.c" \
        -o "$OUT/q9x86_modfix"
fi
"$OUT/q9x86_modfix" "$OUT/pipeman"
