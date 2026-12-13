#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         run_compare.sh
#
# Description:  Compare the x86 I/O manager of this repository with the existing one: every I/O
#               test module runs in QEMU (kernel/ports/x86/run_qemu_orig.sh) once with the
#               existing "ioman" from Q9X_ORIG_DIR and once with ours; the step lines of the test
#               modules ("q9io...: <step> <error> <value>"), the test result and a memory leak the
#               kernel reports must match, except for the known differences below (decided in
#               ioman/docs/contract_x86.md).
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version                                                          | afoe
# 26-11-27| 0.11| Tests q9iogs, q9iopp, q9iodl (with a disk image), q9iodl-s              | afoe
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: Q9X_ORIG_DIR=/path/to/the/modules sh run_compare.sh [test...]
#   Tests: q9io q9io-echo q9iot q9iod q9iol q9iol-s q9iosv q9iothr q9iothr-d q9ioal q9iocf q9iogs
#   q9iopp q9iodl q9iodl-s q9iomp (default: all). q9iodl needs an OS-9000 disk image in Q9X_COMPARE_DISK
#   (used as a snapshot, never changed) and is left out without it.
#   Q9X_COMPARE_WORK is the work directory (default /tmp/q9ioxc); keep it short, QEMU's monitor
#   socket path must stay below 104 bytes. Exit status: number of tests whose output differs
#   or that end without a test result.

set -u

[ -n "${Q9X_ORIG_DIR:-}" ] || { echo "set Q9X_ORIG_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
kernel=$(cd "$here/../../../kernel/ports/x86" && pwd)
work=${Q9X_COMPARE_WORK:-/tmp/q9ioxc}
mkdir -p "$work"

sh "$here/build_ioman.sh" > "$work/build.log" 2>&1 || { tail -20 "$work/build.log"; exit 1; }
own=$here/build/ioman/ioman

# test: name, first process, parameters, COM1 input, input delay, modules after the I/O manager,
# "disk" when the test needs Q9X_COMPARE_DISK
spec() {
    case "$1" in
        q9io)      echo "q9io|q9 test|||scf picsub sc16550 t1" ;;
        q9io-echo) echo "q9io|echo hello from echo|||scf picsub sc16550 t1 echo csl" ;;
        q9iot)     echo 'q9iot|q9 test|hello\rxyz||scf picsub sc16550 t1' ;;
        q9iod)     echo "q9iod|q9 test|||rbf ram r0" ;;
        q9iol)     echo 'q9iol|q9 test|hello\r|4|scf picsub sc16550 t1' ;;
        q9iol-s)   echo 'q9iol|s|hello\r|4|scf picsub sc16550 t1' ;;
        q9iosv)    echo "q9iosv|q9 test|||scf picsub sc16550 t1" ;;
        q9iothr)   echo "q9iothr|q9 test|||scf picsub sc16550 t1" ;;
        q9iothr-d) echo "q9iothr|d|||rbf ram r0" ;;
        q9ioal)    echo "q9ioal|q9 test|||scf picsub sc16550 t1" ;;
        q9iocf)    echo "q9iocf|q9 test|||scf picsub sc16550 t1" ;;
        q9iogs)    echo "q9iogs|q9 test|||scf picsub sc16550 t1 rbf ram r0" ;;
        q9iopp)    echo "q9iopp|q9 test|||pipeman pipe" ;;
        q9iodl)    echo "q9iodl|q9 test|||picsub rbf rb1003 h0|disk" ;;
        q9iodl-s)  echo "q9iodl|s|||picsub csl sysmbuf mbinstall spf spf_rx spip ip0" ;;
        q9iomp)    echo 'q9iomp|q9 test|hello\rxyz\r||scf picsub sc16550 t1' ;;
        *)         return 1 ;;
    esac
}

# run: test, I/O manager, work directory; prints the step lines to <dir>.steps
run() {
    IFS='|' read -r first params input delay modules disk <<EOF
$(spec "$1")
EOF
    disk=${disk:+${Q9X_COMPARE_DISK:-}}
    # shellcheck disable=SC2086
    (cd "$kernel" && Q9X_PARAMS="$params" Q9X_INPUT="$input" Q9X_INPUT_DELAY="${delay:-3}" \
        Q9X_DISK="$disk" Q9X_WORK="$3" Q9X_QEMU_TIMEOUT=40 \
        sh run_qemu_orig.sh "$first" "$2" $modules > "$3.log" 2>&1)
    grep -a -o -E "q9io[a-z]*: .*|TEST (PASS|FAIL)|memory leak: [0-9]+ bytes|hello from echo" \
        "$3/serial.log" 2>/dev/null \
        | grep -a -v -E "$known" > "$3.steps"
}

# Known differences: steps whose lines are left out of the comparison.
# - pdstate, callback (q9iol): contract item 8, the callback is not offered (no file manager uses it)
# - ciop-mod (q9iomp): our I/O manager checks the buffer of Q$CIOProc, the existing one does not
known='^q9iol: (pdstate |callback)|^q9iomp: ciop-mod'

tests=${*:-"q9io q9io-echo q9iot q9iod q9iol q9iol-s q9iosv q9iothr q9iothr-d q9ioal q9iocf q9iogs
q9iopp q9iodl q9iodl-s q9iomp"}
failed=0
n=0
for t in $tests; do
    spec "$t" > /dev/null || { echo "unknown test '$t'" >&2; exit 2; }
    case "$(spec "$t")" in
        *"|disk") [ -n "${Q9X_COMPARE_DISK:-}" ] || { echo "$t: left out (no Q9X_COMPARE_DISK)"; continue; } ;;
    esac
    n=$((n + 1))
    run "$t" ioman "$work/r$n"
    run "$t" "$own" "$work/o$n"
    if ! grep -q "TEST " "$work/r$n.steps" || ! grep -q "TEST " "$work/o$n.steps"; then
        echo "$t: no test result (logs in $work/r$n, $work/o$n)"
        failed=$((failed + 1))
    elif diff "$work/r$n.steps" "$work/o$n.steps" > "$work/d$n.txt"; then
        echo "$t: same as the existing I/O manager"
    else
        echo "$t: differs (< existing, > ours):"
        sed -n 's/^[<>] /    &/p' "$work/d$n.txt"
        failed=$((failed + 1))
    fi
done
exit "$failed"
