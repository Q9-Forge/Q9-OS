#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the pipe file manager module pipeman with the QCC chain (C part
#               pipe_68k/q9pipe.c, entry pipe_68k/q9pipe_68k_entry.a). The test is in tests/.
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
# 26-12-06| 0.11| Update qir68k output flag from -os9 to -native                           | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Environment:
#   Q9SDK    Q9 SDK directory (required)
#   Q9CMDS   directory with qcpp qcir qir68k qo68k qr68k ql68k (default: $Q9SDK/DEVTOOLS/MACOS_ARM64/BIN)
#   OUT      output directory (default: ./build)
# The module gets the owner 0.0: the I/O manager accepts file managers of the system group only.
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
"$Q9CMDS/qcpp" "$here/pipe_68k/q9pipe.c" "$OUT/q9pipe.i"
"$Q9CMDS/qcir" "@$OUT/q9pipe.i" > "$OUT/q9pipe.ir"
"$Q9CMDS/qir68k" "$OUT/q9pipe.ir" "$OUT/q9pipe.s68" -native -part
"$Q9CMDS/qo68k" "$OUT/q9pipe.s68" "$OUT/q9pipe_o.s68"
"$Q9CMDS/qr68k" "$OUT/q9pipe_o.s68" "$OUT/q9pipe.r"
"$Q9CMDS/qr68k" "$here/pipe_68k/q9pipe_68k_entry.a" "$OUT/q9pipe_68k_entry.r"
"$Q9CMDS/ql68k" "$OUT/q9pipe_68k_entry.r" "$OUT/q9pipe.r" -O="$OUT/pipeman" -n=pipeman -gu=0.0
echo "module: $OUT/pipeman ($(wc -c < "$OUT/pipeman") bytes)"
