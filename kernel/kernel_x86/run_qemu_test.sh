#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         run_qemu_test.sh
#
# Description:  Build the test kernel, boot it in QEMU with the test boot file and check exit
#               status and serial log.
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
# 26-11-25| 0.11| Expect 19 modules (test module q9iot added)                              | cla
# 26-11-26| 0.12| Expect 20 modules (test module q9iod added)                              | cla
# 26-11-26| 0.13| Expect 21 modules (test module q9iol added)                              | afoe
# 26-11-26| 0.14| Expect 22 modules (test module q9iosv added)                             | afoe
# 26-11-26| 0.15| Expect 23 modules (test module q9iothr added)                            | afoe
# 26-11-26| 0.16| Expect 24 modules (test module q9ioal added)                             | afoe
# 26-11-26| 0.17| Expect 25 modules (test module q9iocf added)                             | afoe
# 26-11-26| 0.18| Expect 26 modules (test module q9iogs added)                             | afoe
# 26-11-26| 0.19| Expect 27 modules (test module q9iopp added)                             | afoe
# 26-11-27| 0.20| Expect 28 modules (test module q9iodl added)                             | afoe
# 26-11-27| 0.21| Expect 29 modules (test module q9iomp added)                             | afoe
# 26-11-27| 0.22| Expect 30 modules; q9nopre: no switch and no kill inside a service     | afoe
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh run_qemu_test.sh [output-directory]    (default: ./build)
# Environment:
#   Q9X_QEMU_TIMEOUT  watchdog in seconds (default 30)

set -eu

srcdir=$(cd "$(dirname "$0")" && pwd)
outdir=${1:-"$srcdir/build"}
timeout=${Q9X_QEMU_TIMEOUT:-30}
[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"

Q9X_VARIANT=test sh "$srcdir/build.sh" "$outdir"

log="$outdir/serial.log"
rm -f "$log"

# The kernel leaves QEMU through isa-debug-exit: 33 = pass, 35 = fail.
qemu-system-i386 -machine pc -cpu qemu32 -m 32 \
    -kernel "$outdir/q9kernel.elf" -initrd "$outdir/bootfile" \
    -display none -monitor none -serial "file:$log" -no-reboot \
    -device isa-debug-exit,iobase=0xf4,iosize=0x04 &
qemu_pid=$!

# Watchdog: kill QEMU when the kernel hangs.
( sleep "$timeout"; kill "$qemu_pid" 2>/dev/null ) >/dev/null 2>&1 &
watchdog_pid=$!

status=0
wait "$qemu_pid" || status=$?
kill "$watchdog_pid" 2>/dev/null || true
wait "$watchdog_pid" 2>/dev/null || true

echo "----- serial log -----"
cat "$log" 2>/dev/null || true
echo "----------------------"

result=0
if [ "$status" -ne 33 ]; then
    echo "FAIL: QEMU exit status $status (expected 33)"
    result=1
fi

# expect <count> <text>: the log must contain text exactly count times.
expect() {
    found=$(grep -c -F "$2" "$log" || true)
    if [ "$found" -ne "$1" ]; then
        echo "FAIL: expected $1 x '$2', found $found"
        result=1
    fi
}

expect 1 "Q9X: selftest passed"
expect 1 "Q9X: 30 module(s) in directory"
expect 1 "q9sysmod: services registered"
expect 1 "Q9X: system module 'q9sysmod' started"
expect 1 "Q9X: system module 'nosuchmod' not found, skipped"
expect 1 "Q9X: services installed: 75 user state, 88 system state"
expect 1 "q9chain: chained"
expect 0 "q9chain: ERROR"
expect 1 "ended with status 120"
expect 3 "q9io: open failed"
expect 3 "ended with status 208"
expect 1 "Q9X: init module: Q9-OS x86 test system, Q9-OS/x86 V0.1"
expect 1 "Q9X: config: 48 processes, 100 ticks/s, slice 2, 256 services, first process 'sysgo'"
expect 1 "sysgo: start"
expect 6 "q9child: tick"
expect 1 "q9crash: executing ud2"
expect 1 "killed by trap 6"
expect 1 "q9priv: executing cli"
expect 1 "killed by trap 13"
expect 1 "q9super: ring 0 ok"
expect 1 "q9nopre: entry mark 01"
expect 1 "q9nopre: int   mark 01"
expect 2 "(q9nopre) ended with status 17"
expect 1 "q9nopre: kill  mark 01"
expect 1 "(q9nopre) ended with status 228"
expect 1 "sysgo: children collected"
expect 5 "q9sig: ready"
expect 1 "q9sig: signal 3 intercepted"
expect 4 "q9sig: woke"
expect 4 "ended with status 7"
expect 1 "Q9X: Q\$Sysdbg from process 2 (11, 22): no system debugger"
expect 1 "(q9dbgt) ended with status 12"
expect 1 "(q9dbgt) ended with status 228"
expect 6 "ended with status 228"
expect 3 "q9lock: waiting for the lock"
expect 1 "q9lock: got the lock"
expect 3 "q9klock: waiting for the lock"
expect 1 "q9klock: got the lock"
expect 3 "q9ilock: waiting for the lock"
expect 1 "q9ilock: got the lock"
expect 3 "ended with status 16"
expect 3 "ended with status 35"
expect 2 "q9event: waiting for the event"
expect 1 "ended with status 65"
expect 1 "ended with status 83"
expect 1 "sysgo: done"
expect 0 "ERROR"
expect 0 "PANIC"
expect 1 "Q9X: TEST PASS"

if [ "$result" -eq 0 ]; then
    echo "QEMU boot test passed."
fi
exit "$result"
