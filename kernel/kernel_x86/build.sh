#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Build the Q9-OS x86 kernel image (ELF32, Multiboot) and the test boot file with
#               clang and ld.lld.
# Owner:        cla / afoe
# Version:      0.32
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
# 26-12-06| 0.23| Link kernel_common primitives (endian, modcheck, string)                 | gud
# 26-12-06| 0.24| Link kernel_common q9k_time                                              | gud
# 26-12-06| 0.25| Link kernel_common q9k_sched                                             | gud
# 26-12-06| 0.26| Link kernel_common q9k_event                                             | gud
# 26-12-06| 0.27| Link kernel_common q9k_sig                                               | gud
# 26-12-06| 0.28| Link kernel_common q9k_sema                                              | gud
# 26-12-06| 0.29| Link kernel_common q9k_alarm                                             | gud
# 26-12-07| 0.30| Link kernel_common q9k_irqtab                                            | gud
# 26-12-07| 0.31| Link kernel_common q9k_lock                                              | gud
# 26-12-07| 0.32| Link kernel_common q9k_proc                                              | gud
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
kcommon=$(cd "$srcdir/../kernel_common" && pwd)
outdir=${1:-"$srcdir/build"}
variant=${Q9X_VARIANT:-test}

# Homebrew tools (ld.lld, qemu) are not in PATH of non-login shells.
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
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
-Wall -Wextra -Werror -I$srcdir $defs"
asflags="$target -I$srcdir"

c_sources="q9x86_main q9x86_console q9x86_fmt q9x86_string q9x86_gdt
q9x86_trap q9x86_irq q9x86_bootinfo q9x86_arena q9x86_module q9x86_moddir
q9x86_proc q9x86_sched q9x86_syscall q9x86_svc q9x86_task q9x86_selftest
q9x86_initmod q9x86_sysmod q9x86_irqtab q9x86_event q9x86_lock q9x86_info
q9x86_mdnode q9x86_load q9x86_alarm q9x86_sema q9x86_debug"
s_sources="q9x86_entry q9x86_isr q9x86_native"
modules="init q9sysmod sysgo q9child q9crash q9priv q9super q9nopre q9sig q9lock
q9klock q9ilock q9event q9io q9iot q9iod q9iol q9iosv q9iothr q9ioal q9iocf q9iogs q9iopp q9iodl q9iomp q9sub q9chain q9trap q9thread q9dbgt"

mkdir -p "$outdir/obj" "$outdir/mod"
cd "$srcdir"

# ---- kernel image -----------------------------------------------------------
objects=""
for name in $s_sources; do
    # shellcheck disable=SC2086
    "$cc" $asflags -c "$name.S" -o "$outdir/obj/$name.o"
    objects="$objects $outdir/obj/$name.o"
done
for name in $c_sources; do
    # shellcheck disable=SC2086
    "$cc" $cflags -c "$name.c" -o "$outdir/obj/$name.o"
    objects="$objects $outdir/obj/$name.o"
done
for name in q9k_endian q9k_modcheck q9k_string q9k_time q9k_sched q9k_event q9k_sig q9k_sema q9k_alarm q9k_irqtab q9k_lock q9k_proc; do
    # shellcheck disable=SC2086
    "$cc" $cflags -c "$kcommon/$name.c" -o "$outdir/obj/$name.o"
    objects="$objects $outdir/obj/$name.o"
done
# shellcheck disable=SC2086
"$ld" -m elf_i386 -T q9x86_kernel.ld --build-id=none -z max-page-size=0x1000 \
    -o "$outdir/q9kernel.elf" $objects

# ---- test modules and boot file ----------------------------------------------
"$hostcc" -std=c11 -Wall -Wextra -Werror -DQ9X_HOSTED -I"$srcdir" \
    q9x86_modfix.c q9x86_module.c "$kcommon/q9k_endian.c" "$kcommon/q9k_modcheck.c" \
    "$kcommon/q9k_string.c" -o "$outdir/q9x86_modfix"
: > "$outdir/bootfile"
for name in $modules; do
    # shellcheck disable=SC2086
    "$cc" $asflags -I"$srcdir/tests/modules" -c "tests/modules/$name.S" \
        -o "$outdir/mod/$name.o"
    # Flat binary at offset 0: the module is position independent.
    "$ld" -m elf_i386 --oformat=binary --image-base=0 -Ttext=0 -e mod_start \
        -o "$outdir/mod/$name" "$outdir/mod/$name.o"
    "$outdir/q9x86_modfix" "$outdir/mod/$name"
    cat "$outdir/mod/$name" >> "$outdir/bootfile"
done

echo "built $outdir/q9kernel.elf ($variant) and $outdir/bootfile"
