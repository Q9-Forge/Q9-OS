#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         test_x86_image.sh
#
# Description:  Automated QEMU smoke test for the pure Q9 x86 image: builds the release kernel and
#               all 13 Q9-native x86 modules (zero reference binaries), boots in qemu-system-i386,
#               drives q9sh over COM1 (ver, echo, set/env, mdir, mfree, procs, /n0 redirection,
#               exit), and verifies all expected outputs with a strict timeout.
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
# Usage: sh tools/image/x86/test_x86_image.sh [work-directory]
set -eu

here=$(cd "$(dirname "$0")" && pwd)
work=${1:-/tmp/q9x86-image-test}
timeout_sec=${Q9X_QEMU_TIMEOUT:-20}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"

rm -rf "$work"
mkdir -p "$work"

Q9X_VARIANT=release Q9X_SYSGO_PARAMS=once sh "$here/mk_x86_image.sh" "$work"

mkfifo "$work/com1.in" "$work/com1.out"
: > "$work/serial.log"
cat "$work/com1.out" > "$work/serial.log" &
reader_pid=$!

qemu-system-i386 -machine pc -cpu qemu32 -m 64 \
    -kernel "$work/q9kernel.elf" -initrd "$work/bootfile" \
    -display none -serial "pipe:$work/com1" -no-reboot &
qemu_pid=$!

cleanup() {
    kill "$qemu_pid" 2>/dev/null || true
    kill "$reader_pid" 2>/dev/null || true
}
trap cleanup EXIT

# Wait until q9sh prompt appears (max 10s), then feed commands paced over COM1.
(
    exec 3> "$work/com1.in"
    i=0
    while [ "$i" -lt 100 ]; do
        if grep -q "q9\$ " "$work/serial.log" 2>/dev/null; then
            break
        fi
        sleep 0.1
        i=$((i + 1))
    done
    for cmd in \
        "ver" \
        "echo hello from pure q9 x86" \
        "set Q9MODE=pure" \
        "env" \
        "mdir" \
        "mfree" \
        "procs" \
        "echo SHOULD_NOT_PRINT >/n0" \
        "echo after null ok" \
        "exit"
    do
        printf '%s\r' "$cmd" >&3
        sleep 0.25
    done
    sleep 1
    exec 3>&-
) &
writer_pid=$!

# Poll for clean shutdown line up to timeout_sec.
elapsed=0
while [ "$elapsed" -lt $((timeout_sec * 10)) ]; do
    if grep -q "Q9X: all processes ended" "$work/serial.log" 2>/dev/null; then
        sleep 0.2
        break
    fi
    if ! kill -0 "$qemu_pid" 2>/dev/null; then
        break
    fi
    sleep 0.1
    elapsed=$((elapsed + 1))
done

kill "$qemu_pid" 2>/dev/null || true
wait "$qemu_pid" 2>/dev/null || true
kill "$writer_pid" 2>/dev/null || true
wait "$writer_pid" 2>/dev/null || true
sleep 0.1
kill "$reader_pid" 2>/dev/null || true
wait "$reader_pid" 2>/dev/null || true
trap - EXIT

echo "----- pure Q9 x86 serial log -----"
tr -d '\r' < "$work/serial.log"
echo "----------------------------------"

log="$work/serial.clean.log"
tr -d '\r' < "$work/serial.log" > "$log"

fail=0
check() {
    desc=$1
    pat=$2
    if grep -qF "$pat" "$log"; then
        echo "ok    $desc"
    else
        echo "FAIL  $desc (missing: $pat)"
        fail=1
    fi
}

check "kernel booted with 13 Q9 modules"        "Q9X: 13 module(s) in directory"
check "init module loaded"                      "Q9X: init module: Q9-OS x86 pure Q9 system"
check "ioman_x86 started"                       "Q9X: system module 'ioman' started"
check "sysgo started as process 2"              "Q9X: starting 'sysgo' as process 2"
check "sysgo console output via /term"          "Q9-OS/x86 pure Q9 system starting..."
check "q9sh interactive banner"                 "Q9-OS/x86 q9sh ready"
check "q9sh built-in ver"                       "Q9-OS/x86 pure Q9 system (q9sh 0.10)"
check "external echo module via fork/wait"      "hello from pure q9 x86"
check "q9sh set/env built-in"                   "Q9MODE=pure"
check "external mdir lists ioman"               "  ioman ("
check "external mdir lists scf"                 "  scf ("
check "external mdir lists sc16550"             "  sc16550 ("
check "external mdir lists q9sh"                "  q9sh ("
check "external mfree reports KiB"              "free segments)"
check "external procs lists sysgo"              "  sysgo"
check "external procs lists q9sh"               "  q9sh"
check "external procs lists procs"              "  procs"
check "output after /n0 redirect"               "after null ok"
check "sysgo clean shutdown after q9sh exit"    "sysgo: q9sh exited, shutting down"
check "kernel all processes ended"              "Q9X: all processes ended"

# Ensure redirected line was not printed on its own stdout line (only echoed in command line).
if grep -q '^SHOULD_NOT_PRINT$' "$log"; then
    echo "FAIL  /n0 redirection leaked output to stdout"
    fail=1
else
    echo "ok    /n0 redirection discarded stdout cleanly"
fi

if [ "$fail" -ne 0 ]; then
    echo "PURE Q9 X86 IMAGE TEST FAILED" >&2
    exit 1
fi
echo "ALL TESTS OK (pure Q9 x86 image)"
