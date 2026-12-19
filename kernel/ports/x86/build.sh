#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Build the Q9-OS x86 kernel image (ELF32, Multiboot) and the test boot file with
#               clang and ld.lld.
# Owner:        cla / afoe
# Version:      0.22
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-25| 0.11| Test module q9iot for the I/O manager path services                      | cla
# 26-11-26| 0.12| Test module q9iod for the disk services                                  | cla
# 26-11-26| 0.13| Test module q9iol for the locks of the I/O manager                       | afoe
# 26-11-26| 0.14| Test module q9iosv for the service tables of the I/O manager            | afoe
# 26-11-26| 0.15| Test module q9iothr for the thread fields of the I/O process descriptor | afoe
# 26-11-26| 0.16| Test module q9ioal for the alias list of the I/O manager                 | afoe
# 26-11-26| 0.17| Test module q9iocf for Q$Config (path table size)                        | afoe
# 26-11-26| 0.18| Test module q9iogs for device-independent status codes                  | afoe
# 26-11-26| 0.19| Test module q9iopp for pipes                                             | afoe
# 26-11-27| 0.20| Test module q9iodl for two attaches of one device at the same time      | afoe
# 26-11-27| 0.21| Test module q9iomp for the buffer checks behind the I/O services        | afoe
# 26-11-27| 0.22| Test module q9nopre: system state is not preempted                      | afoe
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh build.sh [output-directory]            (default: ./build)
# Environment:
#   Q9X_VARIANT  test (default: self test + QEMU exit) or release
#   Q9X_CC, Q9X_LD, CC   cross compiler, linker, host compiler
#   Q9X_TRACE    set: log every failing service call (diagnostics)
#   Q9X_TRACE_PROC  process name: log all its service calls (diagnostics)

set -eu

srcdir=$(cd "$(dirname "$0")" && pwd)
outdir=${1:-"$srcdir/build"}
variant=${Q9X_VARIANT:-test}
q9boot_only=${Q9X_BOOTLOADER:-0}

# Homebrew tools (ld.lld, qemu) are not in PATH of non-login shells.
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
[ -d /opt/homebrew/opt/llvm/bin ] && PATH="$PATH:/opt/homebrew/opt/llvm/bin"
# A developer PATH may contain a target-only Clang (e.g. mc6809).
# Prefer the selected Xcode toolchain on macOS; Q9X_CC remains explicit.
if [ -n "${Q9X_CC:-}" ]; then
    cc=$Q9X_CC
elif [ "$(uname -s)" = Darwin ]; then
    cc=$(xcrun --find clang)
else
    cc=clang
fi
ld=${Q9X_LD:-ld.lld}
hostcc=${CC:-cc}

case "$variant" in
    test)    defs="-DQ9X_SELFTEST -DQ9X_TEST_EXIT" ;;
    release) defs="" ;;
    *)       echo "unknown Q9X_VARIANT '$variant'" >&2; exit 1 ;;
esac
# Q9X_TRACE=1: diagnostic build that logs failing services.
[ -n "${Q9X_TRACE:-}" ] && defs="$defs -DQ9X_TRACE"
# Q9X_TRACE_PROC=name: also log every service call of that process.
[ -n "${Q9X_TRACE_PROC:-}" ] &&
    defs="$defs -DQ9X_TRACE_PROC=\"$Q9X_TRACE_PROC\""

target="--target=i386-unknown-none-elf -march=i386"
cflags="$target -std=c11 -O2 -g -ffreestanding -fno-builtin -fno-pic \
-fno-stack-protector -fno-asynchronous-unwind-tables -mgeneral-regs-only \
-Wall -Wextra -Werror -I$srcdir/port -I$srcdir -I$srcdir/../../core -I$srcdir/../../paramblock -I$srcdir/../../../include $defs"
asflags="$target -I$srcdir -I$srcdir/../../core -I$srcdir/../../paramblock"
if [ "$q9boot_only" = 1 ]; then
    asflags="$asflags -DQ9X_Q9BOOT_ONLY"
    kernel_entry="-e Q9X_Q9BootEntry"
else
    kernel_entry=""
fi

port_c_sources="q9x86_console q9x86_gdt q9x86_trap_init q9x86_platform
q9x86_selftest"
if [ "$q9boot_only" != 1 ]; then
    port_c_sources="$port_c_sources boot/multiboot"
fi
if [ "${Q9X_ETHERNET:-0}" = 1 ]; then
    port_c_sources="$port_c_sources ethernet ../../../manager/network/paramblock/net"
    cflags="$cflags -DQ9X_ETHERNET"
fi
s_sources="q9x86_entry q9x86_isr q9x86_native"
modules="platform init q9sysmod sysgo q9child q9crash q9priv q9super q9nopre q9sig q9lock
q9klock q9ilock q9event q9io q9iot q9iod q9iol q9iosv q9iothr q9ioal q9iocf q9iogs q9iopp q9iodl q9iomp q9sub q9chain q9trap q9thread q9dbgt"

mkdir -p "$outdir/obj/boot" "$outdir/obj" "$outdir/mod"
cd "$srcdir"

# ---- kernel image -----------------------------------------------------------
objects=""
for name in $s_sources; do
    # shellcheck disable=SC2086
    "$cc" $asflags -c "$name.S" -o "$outdir/obj/$name.o"
    objects="$objects $outdir/obj/$name.o"
done
for group in core paramblock; do
  for name in $(cat "../../$group/sources.txt"); do
    # shellcheck disable=SC2086
    "$cc" $cflags -c "../../$group/$name.c" -o "$outdir/obj/$name.o"
    objects="$objects $outdir/obj/$name.o"
  done
done
for name in $port_c_sources; do
    obj="$outdir/obj/${name##*/}.o"
    # shellcheck disable=SC2086
    "$cc" $cflags -c "$name.c" -o "$obj"
    objects="$objects $obj"
done
# shellcheck disable=SC2086
"$ld" -m elf_i386 -T q9x86_kernel.ld $kernel_entry --build-id=none -z max-page-size=0x1000 \
    -o "$outdir/q9kernel.elf" $objects
python3 "$srcdir/q9x86_kernelmodfix.py" "$outdir/q9kernel.elf" \
    "$outdir/kernel.mod" "$outdir/kernel.ramsize"

# ---- test modules and boot file ----------------------------------------------
"$hostcc" -std=c11 -Wall -Wextra -Werror -DQ9X_HOSTED -I"$srcdir" \
    -I"$srcdir/../../core" -I"$srcdir/../../paramblock" ../../../tools/q9build/modfix.c ../../core/q9k_module.c \
    -o "$outdir/q9x86_modfix"
: > "$outdir/bootfile"
for name in $modules; do
    source="tests/modules/$name.S"
    if [ "$name" = platform ]; then source=platform.S; fi
    # shellcheck disable=SC2086
    "$cc" $asflags -c "$source" \
        -o "$outdir/mod/$name.o"
    # Flat binary at offset 0: the module is position independent.
    "$ld" -m elf_i386 --oformat=binary --image-base=0 -Ttext=0 -e mod_start \
        -o "$outdir/mod/$name" "$outdir/mod/$name.o"
    "$outdir/q9x86_modfix" "$outdir/mod/$name"
    cat "$outdir/mod/$name" >> "$outdir/bootfile"
done

echo "built $outdir/q9kernel.elf ($variant) and $outdir/bootfile"
