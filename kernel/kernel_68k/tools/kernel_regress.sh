#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         kernel_regress.sh
#
# Description:  One command for the regression run of the 68k kernel. Every stage reports ok or
#               FAIL; at the end the sum and the exit code. Wine builds must not run in parallel,
#               so the stages run one after the other. The emulator is copied under another name,
#               so a "pkill q9.exe" of another session on this machine cannot end the run.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-26| 0.11| Stage: login test with the own I/O manager                               | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/kernel_regress.sh [--variant atomic|development|both] [--quick]
# Stages:
#   1.  host tests          tests/run_hosttests.sh (all test_q9m68k_*.c)
#   2.  login test          tools/login_shell_test.sh <variant> (boot -> sysgo -> startup -> tsmon
#                           -> login -> mshell -> commands and test programs)
#   3.  long run            tools/leak_test.sh 64 8 (192 forks, memory balance)
#   4.  parallel run        tools/leak_test.sh 24 2 with 5 concurrent processes
#   5.  open path           tools/leak_test.sh 12 4 with openleak (process end closes manager paths)
#   6.  interrupt injection long run, parallel run and login test with Q9_TIMER_PERIOD_MS=1
#   7.  Q$TLink errors      tools/leak_test.sh 12 4 with tlinkerr
#   8.  debugger calls      tools/leak_test.sh 8 2 with dbgtest
#   9.  semaphores/alarms   tools/leak_test.sh with semtest (8/2) and alarmtest (3/1)
#   10. own I/O manager     tools/ioman_emu_test.sh <variant> (test build), then
#                           tools/ioman_login_test.sh <variant> (login test with the real build)
#   11. probes              startup_shell_test.sh, mgrpath_probe_test.sh, q9dbg_version_probe_test.sh,
#                           malformed_boot_test.sh (default variant only)
#   --quick: stage 1 only (no emulator, no Wine build).
# Environment: FLUX (emulator tree, default the canonical path), REFBOOT (reference boot file with
#   tsmon/login/mshell)
#--------------------------------------------------------------------------------------------------
set -u
KDIR=$(cd "$(dirname "$0")/.." && pwd)
HERE="$KDIR/tools"
VARIANT=both; QUICK=0
while [ $# -gt 0 ]; do
    case "$1" in
        --variant) VARIANT=${2:-}; shift 2;;
        --quick)   QUICK=1; shift;;
        -h|--help) sed -n '2,40p' "$0"; exit 0;;
        *) echo "unknown option: $1" >&2; exit 2;;
    esac
done
case "$VARIANT" in atomic|development|both) ;; *) echo "--variant: atomic|development|both" >&2; exit 2;; esac

CANON=/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK/SRC/SYSTEM
[ -n "${FLUX:-}" ]    || export FLUX=$CANON/Q9-Flux/Q9-Flux-68k
[ -n "${REFBOOT:-}" ] || export REFBOOT=$CANON/Q9-Flux/.hide/OS9Boot.noprot.test

pass=0; fail=0; failed=()

#--------------------------------------------------------------------------------------------------
# Function:     stage
# Description:  Runs one stage and counts the result.
# Parameter:    $1 name, rest command
# Return:       -
#--------------------------------------------------------------------------------------------------
stage() {
    local name=$1; shift
    local t0=$SECONDS
    echo "=== $name"
    if "$@"; then pass=$((pass+1)); echo "--- ok   $name ($((SECONDS-t0)) s)"
    else          fail=$((fail+1)); failed+=("$name"); echo "--- FAIL $name ($((SECONDS-t0)) s)"; fi
}

stage "host tests (all test_q9m68k_*)" env CC="${CC:-gcc}" bash "$KDIR/tests/run_hosttests.sh"

if [ "$QUICK" = 0 ]; then
    [ -x "$FLUX/build/macos/q9.exe" ] || { echo "ERROR: emulator missing: $FLUX/build/macos/q9.exe (set FLUX or use --quick)" >&2; exit 2; }
    EMU_DIR=$(mktemp -d "${TMPDIR:-/tmp}/q9kreg.XXXXXX")
    cp "$FLUX/build/macos/q9.exe" "$EMU_DIR/kernelregress-emu" && export Q9M_EMU="$EMU_DIR/kernelregress-emu"
    trap 'rm -rf "$EMU_DIR"' EXIT
    [ -f "$REFBOOT" ] || { echo "ERROR: REFBOOT missing: $REFBOOT" >&2; exit 2; }
    vars=$VARIANT; [ "$VARIANT" = both ] && vars="development atomic"
    for v in $vars; do
        stage "login test [$v]" bash "$HERE/login_shell_test.sh" "$v"
    done
    stage "long run 192 forks, memory balance" bash "$HERE/leak_test.sh" 64 8
    # Five concurrent processes per cycle (two dir with file access through the manager, date,
    # pd, echo; "&" and "wait") with the timer running.
    stage "parallel run 5 processes, memory balance" env Q9M_LEAK_PER=2 \
        'Q9M_LEAK_CMDS=dir /dd/CMDS&dir /dd/SYS&date&pd&echo a&wait;' bash "$HERE/leak_test.sh" 24 2
    # openleak opens /dd/SYS/motd and ends without Q$Close; a path left open makes the next open fail.
    stage "process end with an open manager path" env Q9M_LEAK_PER=2 'Q9M_LEAK_CMDS=openleak;openleak;' \
        bash "$HERE/leak_test.sh" 12 4
    # Q9_TIMER_PERIOD_MS=1 shortens the board tick from 10 to 1 ms, so the interrupt windows are hit
    # ten times as often. An older emulator ignores the variable (then no evidence, but no false alarm).
    stage "interrupt injection: long run, 1 ms tick" env Q9_TIMER_PERIOD_MS=1 bash "$HERE/leak_test.sh" 64 8
    stage "interrupt injection: parallel run, 1 ms tick" env Q9_TIMER_PERIOD_MS=1 Q9M_LEAK_PER=2 \
        'Q9M_LEAK_CMDS=dir /dd/CMDS&dir /dd/SYS&date&pd&echo a&wait;' bash "$HERE/leak_test.sh" 24 2
    stage "interrupt injection: login test, 1 ms tick" env Q9_TIMER_PERIOD_MS=1 bash "$HERE/login_shell_test.sh" development
    stage "Q\$TLink error paths, resource balance" env Q9M_LEAK_PER=2 'Q9M_LEAK_CMDS=tlinkerr;tlinkerr;' \
        bash "$HERE/leak_test.sh" 12 4
    # Needs an emulator with the trace bit enabled.
    stage "debugger calls, resource balance" env Q9M_LEAK_PER=2 'Q9M_LEAK_CMDS=dbgtest;' bash "$HERE/leak_test.sh" 8 2
    stage "semaphores (Q\$Sema P/V), resource balance" env Q9M_LEAK_PER=2 'Q9M_LEAK_CMDS=semtest;' bash "$HERE/leak_test.sh" 8 2
    # alarmtest measures in seconds of the system clock (about 30 s per run), so only three runs.
    stage "alarms (Q\$Alarm matrix), resource balance" env Q9M_LEAK_PER=1 Q9_LEAK_TIMEOUT=400 'Q9M_LEAK_CMDS=alarmtest;' \
        bash "$HERE/leak_test.sh" 3 1
    for v in $vars; do
        stage "own I/O manager [$v]" bash "$HERE/ioman_emu_test.sh" "$v"
    done
    for v in $vars; do
        stage "login test with the own I/O manager [$v]" bash "$HERE/ioman_login_test.sh" "$v"
    done
    for t in startup_shell_test.sh mgrpath_probe_test.sh q9dbg_version_probe_test.sh malformed_boot_test.sh; do
        stage "$t" bash "$HERE/$t"
    done
fi

echo
echo "KERNEL REGRESSION: $pass stages ok, $fail failed"
if [ "$fail" -gt 0 ]; then printf '  FAIL: %s\n' "${failed[@]}"; exit 1; fi
echo "ALL PASSED"
