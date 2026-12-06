#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the driver module qata with the QCC chain and the descriptor module q0
#               (Q9 board, CF port $FFFFE000). The tests are in tests/ (tests/run_tests.sh).
# Owner:        cla / afoe
# Version:      0.13
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-25| 0.11| Test build moved to tests/run_tests.sh                                   | cla
# 26-11-26| 0.12| Owner 0.0 (the I/O manager accepts system modules only)                  | cla
# 26-12-06| 0.13| Replace obsolete qir68k -os9 flag with -native                           | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment:
#   Q9SDK    Q9 SDK directory (required)
#   Q9CMDS   directory with qcpp qcir qir68k qo68k qr68k ql68k (default: $Q9SDK/DEVTOOLS/MACOS_ARM64/BIN)
#   QCC_SRC  optional Q9-QCC source tree; qcir and qir68k are then built fresh from it
#   OUT      output directory (default: ./build)
set -e
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$Q9SDK" ]; then
    echo "Set Q9SDK to the Q9 SDK directory" >&2
    exit 1
fi
Q9CMDS=${Q9CMDS:-$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN}
OUT=${OUT:-$here/build}
tools=$here/../../../tools
mkdir -p "$OUT"

QCIR=$Q9CMDS/qcir
QIR68K=$Q9CMDS/qir68k
if [ -n "$QCC_SRC" ]; then
    cc -std=c89 -w -o "$OUT/qcir" "$QCC_SRC/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c"
    cc -std=c11 -w -x c -o "$OUT/qir68k" "$QCC_SRC/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp"
    QCIR=$OUT/qcir
    QIR68K=$OUT/qir68k
fi

# driver module (-native selects the module output format of qir68k)
"$Q9CMDS/qcpp" "$here/qata.c" "$OUT/qata.i"
"$QCIR" "@$OUT/qata.i" > "$OUT/qata.ir"
"$QIR68K" "$OUT/qata.ir" "$OUT/qata.s68" -native
"$Q9CMDS/qo68k" "$OUT/qata.s68" "$OUT/qata_o.s68"
"$Q9CMDS/qr68k" "$OUT/qata_o.s68" "$OUT/qata.r"
"$Q9CMDS/ql68k" "$OUT/qata.r" -O="$OUT/qata" -gu=0.0
echo "module: $OUT/qata ($(wc -c < "$OUT/qata") bytes)"

# descriptor module for the CF port of the Q9 board
python3 "$tools/mkdesc.py" q0 qata port=0xFFFFE000 devcon=000100000000000000000000 -o "$OUT/q0"
echo "descriptor: $OUT/q0 ($(wc -c < "$OUT/q0") bytes)"
