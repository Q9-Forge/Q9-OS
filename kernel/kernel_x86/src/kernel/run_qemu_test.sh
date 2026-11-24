#!/bin/sh
#
# File:        run_qemu_test.sh
# Description: Build the test kernel, boot it in QEMU with the test boot
#              file and check exit status and serial log.
# Owner:       afoe
# Version:     0.1.0
# Date:        2026-11-14
#
# Edition history:
#   Ed.  Date        Who   Description
#   1    2026-11-14  fbl   Initial version.
#   2    2026-11-14  fbl   Checks for user state, Q$Wait and signals.
#   3    2026-11-15  fbl   Checks for the init module configuration.
#   4    2026-11-15  fbl   Checks for the system module start.
#   5    2026-11-15  fbl   Service count with Q$Findpd/Q$Chkmem and the
#                          I/O fork/exit stand-ins.
#   6    2026-11-15  fbl   q9lock (blocking in system state), new services.
#   7    2026-11-15  fbl   q9klock (kernel locks), q9event (events).
#   8    2026-11-15  fbl   Names, Q$Slink, q9io without I/O manager.
#   9    2026-11-15  fbl   Step 13 (shell and utility services, module
#                          directory services); step 14 (alarms, chain);
#                          q9ilock (blocking INT 0xFF from system state).
#   10   2026-11-15  fbl   Service count with Q$Datmod.
#   11   2026-11-16  fbl   Service count with Q$Setcrc, Q$Sema, Q$Sprior
#                          and Q$Vmodul.
#   12   2026-11-17  fbl   Module q9trap; service count with Q$Tlink,
#                          Q$Tlinkm, Q$Permit, Q$Protect, Q$Aproc and
#                          service 93; a third q9io run (wait for one
#                          child).
#   13   2026-11-17  fbl   Service count with Q$Chainm and Q$Mem.
#   14   2026-11-17  fbl   Service count with the module directory
#                          services and the thread services; module
#                          q9thread.
#   15   2026-11-17  fbl   Service count with Q$Allprc and Q$Retpd.
#   16   2026-11-24  fbl   Service count with Q$Sspd, Q$Nproc, Q$Sysdbg,
#                          Q$Clrsigs, Q$Sigrs, Q$Linkm, Q$Slinkm, Q$Fmod;
#                          two more q9sig runs (step 16); module q9dbgt,
#                          debugger services (step 17).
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
expect 1 "Q9X: 18 module(s) in directory"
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
expect 1 "sysgo: children collected"
expect 5 "q9sig: ready"
expect 1 "q9sig: signal 3 intercepted"
expect 4 "q9sig: woke"
expect 4 "ended with status 7"
expect 1 "Q9X: Q\$Sysdbg from process 2 (11, 22): no system debugger"
expect 1 "(q9dbgt) ended with status 12"
expect 1 "(q9dbgt) ended with status 228"
expect 5 "ended with status 228"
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
