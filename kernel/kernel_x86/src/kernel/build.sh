#!/bin/sh
#
# File:        build.sh
# Description: Build the Q9-OS x86 kernel image (ELF32, Multiboot) and
#              the test boot file with clang and ld.lld.
# Owner:       afoe
# Version:     0.1.0
# Date:        2026-11-14
#
# Edition history:
#   Ed.  Date        Who   Description
#   1    2026-11-14  fbl   Initial version.
#   2    2026-11-14  fbl   Test modules q9priv, q9super, q9sig.
#   3    2026-11-15  fbl   Init module reader and the test init module.
#   4    2026-11-15  fbl   Native call thunks, system module start, q9sysmod.
#   5    2026-11-15  fbl   Test module q9lock; q9x86_irqtab.
#   6    2026-11-15  fbl   q9x86_event, q9x86_lock; modules q9klock, q9event.
#   7    2026-11-15  fbl   Modules q9io, q9sub; Q9X_TRACE.
#   8    2026-11-15  fbl   q9x86_info, q9x86_mdnode, q9x86_load,
#                          q9x86_alarm; modules q9chain, q9ilock.
#   9    2026-11-16  fbl   q9x86_sema; Q9X_TRACE_PROC.
#   10   2026-11-17  fbl   Module q9trap.
#   11   2026-11-17  fbl   Module q9thread.
#   12   2026-11-24  fbl   q9x86_debug (debugger interface).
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

# Homebrew tools (ld.lld, qemu) are not in PATH of non-login shells.
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
cc=${Q9X_CC:-clang}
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
modules="init q9sysmod sysgo q9child q9crash q9priv q9super q9sig q9lock
q9klock q9ilock q9event q9io q9sub q9chain q9trap q9thread q9dbgt"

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
# shellcheck disable=SC2086
"$ld" -m elf_i386 -T q9x86_kernel.ld --build-id=none -z max-page-size=0x1000 \
    -o "$outdir/q9kernel.elf" $objects

# ---- test modules and boot file ----------------------------------------------
"$hostcc" -std=c11 -Wall -Wextra -Werror -DQ9X_HOSTED -I"$srcdir" \
    q9x86_modfix.c q9x86_module.c -o "$outdir/q9x86_modfix"
: > "$outdir/bootfile"
for name in $modules; do
    # shellcheck disable=SC2086
    "$cc" $asflags -I"$srcdir/modules" -c "modules/$name.S" \
        -o "$outdir/mod/$name.o"
    # Flat binary at offset 0: the module is position independent.
    "$ld" -m elf_i386 --oformat=binary --image-base=0 -Ttext=0 -e mod_start \
        -o "$outdir/mod/$name" "$outdir/mod/$name.o"
    "$outdir/q9x86_modfix" "$outdir/mod/$name"
    cat "$outdir/mod/$name" >> "$outdir/bootfile"
done

echo "built $outdir/q9kernel.elf ($variant) and $outdir/bootfile"
