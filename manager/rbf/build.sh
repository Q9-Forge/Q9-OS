#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the RBF file manager module rbf (disk files) with the QCC chain: C part
#               rbf_68k/q9rbf.c, entry rbf_68k/q9rbf_68k_entry.a.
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
"$Q9CMDS/qcpp" "$here/rbf_68k/q9rbf.c" "$OUT/q9rbf.i"
"$Q9CMDS/qcir" "@$OUT/q9rbf.i" > "$OUT/q9rbf.ir"
"$Q9CMDS/qir68k" "$OUT/q9rbf.ir" "$OUT/q9rbf.s68" -native -part
"$Q9CMDS/qo68k" "$OUT/q9rbf.s68" "$OUT/q9rbf_o.s68"
"$Q9CMDS/qr68k" "$OUT/q9rbf_o.s68" "$OUT/q9rbf.r"
"$Q9CMDS/qr68k" "$here/rbf_68k/q9rbf_68k_entry.a" "$OUT/q9rbf_68k_entry.r"
"$Q9CMDS/ql68k" "$OUT/q9rbf_68k_entry.r" "$OUT/q9rbf.r" -O="$OUT/rbf" -n=rbf -gu=0.0
echo "module: $OUT/rbf ($(wc -c < "$OUT/rbf" | tr -d ' ') bytes)"
