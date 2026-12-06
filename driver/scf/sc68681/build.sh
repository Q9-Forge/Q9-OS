#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the serial driver sc68681 (68681 DUART, console) with the QCC chain: C part
#               q9duart.c, entry q9duart_68k_entry.a.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-06| 0.11| Replace obsolete qir68k -os9 flag with -native                           | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment:
#   Q9SDK    Q9 SDK directory (required)
#   Q9CMDS   directory with qcpp qcir qir68k qo68k qr68k ql68k (default: $Q9SDK/DEVTOOLS/MACOS_ARM64/BIN)
#   OUT      output directory (default: ./build)
# The module gets the owner 0.0: the I/O manager accepts modules of the system group only.
set -e
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$Q9SDK" ]; then
    echo "Set Q9SDK to the Q9 SDK directory" >&2
    exit 1
fi
Q9CMDS=${Q9CMDS:-$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN}
OUT=${OUT:-$here/build}
mkdir -p "$OUT"

# C part (-part: no module header, it comes from the entry file)
"$Q9CMDS/qcpp" "$here/q9duart.c" "$OUT/q9duart.i"
"$Q9CMDS/qcir" "@$OUT/q9duart.i" > "$OUT/q9duart.ir"
"$Q9CMDS/qir68k" "$OUT/q9duart.ir" "$OUT/q9duart.s68" -native -part
"$Q9CMDS/qo68k" "$OUT/q9duart.s68" "$OUT/q9duart_o.s68"
"$Q9CMDS/qr68k" "$OUT/q9duart_o.s68" "$OUT/q9duart.r"
"$Q9CMDS/qr68k" "$here/q9duart_68k_entry.a" "$OUT/q9duart_68k_entry.r"
"$Q9CMDS/ql68k" "$OUT/q9duart_68k_entry.r" "$OUT/q9duart.r" -O="$OUT/sc68681" -n=sc68681 -gu=0.0
echo "module: $OUT/sc68681 ($(wc -c < "$OUT/sc68681" | tr -d ' ') bytes)"
