#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the driver module qata with the QCC chain, the descriptor modules q0
#               (board, CF port $FFFFE000) and qtest_desc (test port), and runs the Musashi
#               host test.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment:
#   Q9SDK    Q9 SDK directory (required)
#   Q9CMDS   directory with qcpp qcir qir68k qo68k qr68k ql68k (default: $Q9SDK/macOS/ARM64/CMDS)
#   MUSASHI  Musashi sources (default: the copy in Q9-Flux inside the SDK)
#   QCC_SRC  optional Q9-QCC source tree; qcir and qir68k are then built fresh from it
#   OUT      output directory (default: ./build)
set -e
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$Q9SDK" ]; then
    echo "Set Q9SDK to the Q9 SDK directory" >&2
    exit 1
fi
Q9CMDS=${Q9CMDS:-$Q9SDK/macOS/ARM64/CMDS}
MUSASHI=${MUSASHI:-$Q9SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k/third_party/musashi}
OUT=${OUT:-$here/build}
tools=$here/../../../tools
mkdir -p "$OUT/mus"

QCIR=$Q9CMDS/qcir
QIR68K=$Q9CMDS/qir68k
if [ -n "$QCC_SRC" ]; then
    cc -std=c89 -w -o "$OUT/qcir" "$QCC_SRC/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c"
    cc -std=c11 -w -x c -o "$OUT/qir68k" "$QCC_SRC/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp"
    QCIR=$OUT/qcir
    QIR68K=$OUT/qir68k
fi

# driver module (-os9 selects the module output format of qir68k)
"$Q9CMDS/qcpp" "$here/qata.c" "$OUT/qata.i"
"$QCIR" "@$OUT/qata.i" > "$OUT/qata.ir"
"$QIR68K" "$OUT/qata.ir" "$OUT/qata.s68" -os9
"$Q9CMDS/qo68k" "$OUT/qata.s68" "$OUT/qata_o.s68"
"$Q9CMDS/qr68k" "$OUT/qata_o.s68" "$OUT/qata.r"
"$Q9CMDS/ql68k" "$OUT/qata.r" -O="$OUT/qata"
echo "module: $OUT/qata ($(wc -c < "$OUT/qata") bytes)"

# Musashi is built once
if [ ! -f "$OUT/mus/cpu.o" ]; then
    cc -std=c99 -O2 -o "$OUT/mus/m68kmake" "$MUSASHI/m68kmake.c"
    "$OUT/mus/m68kmake" "$OUT/mus/" "$MUSASHI/m68k_in.c" > /dev/null
    cc -std=c99 -O2 -w -DM68K_EMULATE_TRACE=1 -I"$MUSASHI" -I"$OUT/mus" -c "$MUSASHI/m68kcpu.c" -o "$OUT/mus/cpu.o"
    cc -std=c99 -O2 -w -I"$MUSASHI" -c "$MUSASHI/softfloat/softfloat.c" -o "$OUT/mus/sf.o"
    cc -std=c99 -O2 -w -I"$MUSASHI" -I"$OUT/mus" -c "$OUT/mus/m68kops.c" -o "$OUT/mus/ops.o"
fi
cc -std=c99 -w -I"$MUSASHI" -o "$OUT/qata_test" "$here/tests/qata_test.c" "$OUT/mus/cpu.o" "$OUT/mus/sf.o" "$OUT/mus/ops.o"

# descriptor modules: test port and the CF port of the Q9 board
python3 "$tools/mkdesc.py" qtest qata port=0x00F00000 devcon=000100000000000000000000 -o "$OUT/qtest_desc"
python3 "$tools/mkdesc.py" q0 qata port=0xFFFFE000 devcon=000100000000000000000000 -o "$OUT/q0"
echo "descriptor: $OUT/q0 ($(wc -c < "$OUT/q0") bytes)"
"$OUT/qata_test" "$OUT/qata" "$OUT/qtest_desc"
