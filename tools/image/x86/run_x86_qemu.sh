#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         run_x86_qemu.sh
#
# Description:  Boots a built pure Q9 x86 image (q9kernel.elf + bootfile) in qemu-system-i386.
#               Without Q9X_INPUT it attaches COM1 interactively to the current terminal (exit
#               QEMU with Ctrl-A X). With Q9X_INPUT it drives COM1 via named pipes with a hard
#               timeout.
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
# Usage: sh tools/image/x86/run_x86_qemu.sh [image-directory]
set -eu

here=$(cd "$(dirname "$0")" && pwd)
imgdir=${1:-"$here/build"}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"

if [ ! -f "$imgdir/q9kernel.elf" ] || [ ! -f "$imgdir/bootfile" ]; then
    echo "Image missing in $imgdir; building first..." >&2
    sh "$here/mk_x86_image.sh" "$imgdir"
fi

if [ -z "${Q9X_INPUT:-}" ]; then
    exec qemu-system-i386 -machine pc -cpu qemu32 -m "${Q9X_QEMU_MEM:-64}" \
        -kernel "$imgdir/q9kernel.elf" -initrd "$imgdir/bootfile" \
        -nographic -no-reboot
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/q9x86-run.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkfifo "$work/com1.in" "$work/com1.out"
cat "$work/com1.out" > "$work/serial.log" &
reader_pid=$!

qemu-system-i386 -machine pc -cpu qemu32 -m "${Q9X_QEMU_MEM:-64}" \
    -kernel "$imgdir/q9kernel.elf" -initrd "$imgdir/bootfile" \
    -display none -serial "pipe:$work/com1" -no-reboot &
qemu_pid=$!

(
    sleep "${Q9X_INPUT_DELAY:-1}"
    exec 3> "$work/com1.in"
    printf "$Q9X_INPUT" >&3
    sleep 1
    exec 3>&-
) &

(
    sleep "${Q9X_QEMU_TIMEOUT:-15}"
    kill "$qemu_pid" 2>/dev/null || true
) &
watchdog_pid=$!

wait "$qemu_pid" 2>/dev/null || true
kill "$watchdog_pid" 2>/dev/null || true
wait "$watchdog_pid" 2>/dev/null || true
sleep 0.2
kill "$reader_pid" 2>/dev/null || true
wait "$reader_pid" 2>/dev/null || true

cat "$work/serial.log"
