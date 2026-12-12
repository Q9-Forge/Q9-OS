#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the x86 RBF file manager module build/rbf32 with clang as position-independent
#               code, verifies zero absolute relocations and GOT entries, and finishes the module
#               header with q9x86_modfix.
# Owner:        gud / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
# 26-12-13| 0.11| Module rbf32 (OS-9000 decoder linked in); the 68k file manager is rbf     | cla
#---------+-----+--------------------------------------------------------------------------+------
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/kernel_x86
common=$repo/manager/rbf/rbf_32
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
-Wall -Wextra -Werror -I$here -I$common -I$repo/include -I$kernel -I$kernel/../kernel_common"

"$cc" $target -I"$here" -I"$common" -I"$repo/include" -c "$here/q9rbf_x86_entry.S" -o "$OUT/entry.o"
"$cc" $cflags -c "$common/q9rbf.c" -o "$OUT/q9rbf.o"
"$cc" $cflags -c "$repo/manager/rbf/common/rbf_format.c" -o "$OUT/rbf_format.o"

"$LD" -m elf_i386 -static -T "$here/q9rbf_x86.ld" --emit-relocs \
    -o "$OUT/rbf32.elf" "$OUT/entry.o" "$OUT/q9rbf.o" "$OUT/rbf_format.o"
if llvm-readelf -r "$OUT/rbf32.elf" | grep -E "R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) " ; then
    echo "q9rbf_x86: absolute relocations or GOT entries found" >&2
    exit 1
fi
llvm-objcopy -O binary --only-section=.text "$OUT/rbf32.elf" "$OUT/rbf32"

if [ ! -x "$OUT/q9x86_modfix" ]; then
    "$HOSTCC" -std=c11 -DQ9X_HOSTED -I"$kernel" -I"$kernel/../kernel_common" "$kernel/q9x86_modfix.c" "$kernel/../kernel_common/q9k_module.c" \
        -o "$OUT/q9x86_modfix"
fi
"$OUT/q9x86_modfix" "$OUT/rbf32"
