#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         qcc_probe.sh
#
# Description:  Probe of the 68k kernel with the QCC chain (no link yet): runs every kernel C file
#               through qcpp, qcir, qir68k, qo68k and qr68k, assembles q9m68k_entry.a and the test
#               modules with qr68k, and reports the first failing step of each file. Used to track
#               docs/QCC_BUILD_STATUS.md until the kernel builds with QCC.
#               Usage: tools/qcc_probe.sh [work directory]   (default: /tmp/q9m68k_qccprobe)
#               Environment: Q9CMDS = directory with qcpp qcir qir68k qo68k qr68k
#               (default: $Q9SDK/DEVTOOLS/MACOS_ARM64/BIN).
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-01| 0.10| Initial version                                                          | cla
# 26-12-01| 0.11| Clear the work directory only if it is empty or was made by this script   | cla
#---------+-----+--------------------------------------------------------------------------+------

KDIR=$(cd "$(dirname "$0")/.." && pwd)
Q9CMDS=${Q9CMDS:-${Q9SDK:?set Q9SDK or Q9CMDS}/DEVTOOLS/MACOS_ARM64/BIN}
WORK=${1:-/tmp/q9m68k_qccprobe}
# The work directory is cleared, so only a new or empty directory, or one this script made
# before (marker file), is accepted.
if [ -d "$WORK" ] && [ ! -f "$WORK/.qcc_probe" ] && [ -n "$(ls -A "$WORK")" ]; then
    echo "qcc_probe: $WORK is not empty and was not made by qcc_probe, not cleared" >&2
    exit 2
fi
mkdir -p "$WORK" && cd "$WORK" || exit 1
find . -mindepth 1 -delete
: > .qcc_probe

# Same defines as the development kernel of build.sh (68000, flat memory).
DEFS="-DQ9M_KERNEL_DEVELOPMENT -DQ9M_MEMTRACE_ARENA -DQ9M_DEBUG -DQ9M_ALLOC_STANDARD"
DEFS="$DEFS -DQ9M_BOOT_STARTUP -DQ9M_CPU_68000 -DQ9M_MMU_FLAT"

# Output format option of qir68k: -native in newer builds, -os9 in older ones.
FMT=-native
"$Q9CMDS/qir68k" 2>&1 | grep -q -- -native || FMT=-os9

ok=0; bad=0; runtime="-runtime"
for src in "$KDIR"/q9m68k_*.c; do
    b=$(basename "$src" .c); step=
    if ! "$Q9CMDS/qcpp" $DEFS -I"$KDIR" "$src" "$b.i" > "$b.log" 2>&1; then step=qcpp
    elif ! "$Q9CMDS/qcir" "@$b.i" > "$b.ir" 2>> "$b.log" || grep -q '^FAIL' "$b.ir"; then step=qcir
    elif ! "$Q9CMDS/qir68k" "$b.ir" "$b.s68" $FMT -part $runtime >> "$b.log" 2>&1
    then step=qir68k
    elif ! "$Q9CMDS/qo68k" "$b.s68" "${b}_o.s68" >> "$b.log" 2>&1; then step=qo68k
    elif ! "$Q9CMDS/qr68k" "${b}_o.s68" "$b.r" >> "$b.log" 2>&1; then step=qr68k
    fi
    if [ -z "$step" ]; then
        ok=$((ok + 1)); runtime=""
    else
        bad=$((bad + 1))
        echo "FAIL $b at $step: $(grep -v '^$' "$b.log" | head -2 | tr '\n' ' ' | cut -c1-160)"
    fi
done
echo "C files: $ok ok, $bad failed"

if "$Q9CMDS/qr68k" -aQ9M_DEBUG=1 -aQ9M_TRACEBOOT=0 "$KDIR/q9m68k_entry.a" entry.r > entry.log 2>&1
then echo "q9m68k_entry.a: ok"; else echo "q9m68k_entry.a: FAIL"; head -5 entry.log; fi

m=0; mf=0
for a in "$KDIR"/tests/modules/*.a; do
    n=$(basename "$a" .a)
    if "$Q9CMDS/qr68k" "$a" "$n.r" > "$n.alog" 2>&1; then m=$((m + 1))
    else mf=$((mf + 1)); echo "test module $n: FAIL $(head -1 "$n.alog")"; fi
done
echo "test modules: $m ok, $mf failed"
[ "$bad" -eq 0 ] && [ "$mf" -eq 0 ]
