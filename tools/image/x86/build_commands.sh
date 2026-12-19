#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build_commands.sh
#
# Description:  Builds Q9 x86 session programs and canonical Q9-Tools commands
#               with clang as position-independent code, checks that every module holds zero
#               absolute relocations or GOT entries, and finishes the headers with q9x86_modfix.
# Owner:        gud / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
# 26-12-07| 0.11| Add dir, list, copy, del, makdir and hello commands (step 2)             | gud
# 26-12-07| 0.12| Add ident, date, tmode, login and tsmon commands (step 3)                | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment: CC (clang), LD (ld.lld), HOSTCC (cc), OUT (default ./build)
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/ports/x86
runtime=$repo/lib/q9rt/x86
tools=${Q9_TOOLS_ROOT:-"$repo/../Q9-Tools"}
OUT=${OUT:-$here/build/commands}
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
-Wall -Wextra -Werror -DQ9_PLATFORM_NAME=\"x86\" -I$runtime -I$repo/lib/q9rt -I$repo/include -I$kernel -I$repo/kernel/core -I$repo/kernel/paramblock"

if [ ! -x "$OUT/q9x86_modfix" ]; then
    "$HOSTCC" -std=c11 -DQ9X_HOSTED -I"$kernel" -I"$repo/kernel/core" -I"$repo/kernel/paramblock" "$repo/tools/q9build/modfix.c" "$repo/kernel/core/q9k_module.c" \
        -o "$OUT/q9x86_modfix"
fi

"$cc" $cflags -ffunction-sections -fdata-sections -c "$repo/lib/q9rt/q9rt.c" -o "$OUT/q9rt.o"

build_prog() {
    name=$1
    src=$2
    data_sz=$3
    stack_sz=$4
    shift 4
    "$cc" $target -I"$kernel" -I"$repo/kernel/core" -I"$repo/kernel/paramblock" \
        -DQ9X_MOD_NAME="\"$name\"" \
        -DQ9X_MOD_DATA="$data_sz" \
        -DQ9X_MOD_STACK="$stack_sz" \
        -c "$runtime/q9rt_x86_entry.S" -o "$OUT/${name}_entry.o"
    if [ "$name" = q9sh ]; then
        "$cc" $cflags -DQ9SH_Q9_RUNTIME -DQ9SH_NO_NATIVE_MAIN \
            -DQ9SH_PLATFORM_NAME=\"x86\" -c "$repo/cmds/q9sh/q9sh.c" -o "$OUT/q9sh.o"
        "$cc" $cflags -c "$repo/lib/q9rt/q9param.c" -o "$OUT/q9param.o"
    else
        "$cc" $cflags "$@" -c "$src" -o "$OUT/${name}.o"
    fi
    if [ "$name" = q9sh ]; then
        "$LD" -m elf_i386 -static --gc-sections -T "$runtime/q9prog_x86.ld" --emit-relocs \
            -o "$OUT/${name}.elf" "$OUT/${name}_entry.o" "$OUT/q9rt.o" \
            "$OUT/${name}.o" "$OUT/q9param.o"
    else
        "$LD" -m elf_i386 -static --gc-sections -T "$runtime/q9prog_x86.ld" --emit-relocs \
            -o "$OUT/${name}.elf" "$OUT/${name}_entry.o" "$OUT/q9rt.o" "$OUT/${name}.o"
    fi
    if llvm-readelf -r "$OUT/${name}.elf" | grep -E "R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X) " ; then
        echo "$name: absolute relocations or GOT entries found" >&2
        exit 1
    fi
    llvm-objcopy -O binary --only-section=.text "$OUT/${name}.elf" "$OUT/$name"
    "$OUT/q9x86_modfix" "$OUT/$name"
}

if [ -n "${Q9_INSTALL_INCLUDE:-}" ]; then
    build_prog install "$repo/cmds/install/install.c" 4500000 32768 -I"$Q9_INSTALL_INCLUDE"
    exit 0
fi
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    cflags="$cflags -DQ9_SATA_ROOT"
    if [ "${Q9X_RECOVERY_ONLY:-0}" = 1 ]; then
        cflags="$cflags -DQ9_RECOVERY_ONLY"
    fi
else
    cflags="$cflags -DQ9_DEFAULT_DISK=Q9_SATA_VOLUME"
fi

# The catalog owns source paths and power operations. Keep the 32-bit
# recovery image's data and stack allocations with this target.
PYTHONPATH="$tools/ports/common" python3 - > "$OUT/recovery.list" <<'PYTHON'
import os
from q9_commands import programs, power_operations

layout = {'merge': (256, 8192), 'diskinfo': (256, 16384),
          'q9format': (256, 8192), 'ddsync': (4202496, 16384),
          'reboot': (256, 4096)}
sources = programs('shared', 'pc')
if sources.keys() != layout.keys():
    raise SystemExit(f'Mismatched PC program allocations: {sources.keys() ^ layout.keys()}')
operations = power_operations()
for name, (data, stack) in layout.items():
    if os.getenv('Q9X_USB_BOOT') == '1' or name == 'reboot':
        print(name, data, stack, operations.get(name, '-'), sources[name])
PYTHON
while read -r name data stack op source; do
    if [ "$op" = - ]; then
        build_prog "$name" "$tools/$source" "$data" "$stack"
    else
        build_prog "$name" "$tools/$source" "$data" "$stack" -DQ9_PARAMBLOCK "-DQ9_POWER_OPERATION=$op"
    fi
done < "$OUT/recovery.list"
build_prog sysgo  "$repo/cmds/sysgo/sysgo.c"  256  8192
build_prog q9sh   shared       16384 8192
build_prog login  "$repo/cmds/login/login.c"  256  4096
build_prog tsmon  "$repo/cmds/tsmon/tsmon.c"  256  4096

CC="$cc" LD="$LD" python3 "$here/build_tools.py" "$OUT"
