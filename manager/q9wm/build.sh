#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the window file manager module q9wm with the QCC chain: C parts
#               q9wm_68k/q9wm.c, q9wm_kbd.c and q9wm_gs.c, entry q9wm_68k/q9wm_68k_entry.a.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-15| 0.10| Initial version                                                          | cla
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
QDEFS=${QDEFS:-$Q9SDK/Q9/68K/DEFS/QCC}
OUT=${OUT:-$here/build}
SRC=$here/q9wm_68k
mkdir -p "$OUT"

# C parts (-part: no module header, it comes from the entry file)
for c in q9wm q9wm_kbd q9wm_gs; do
    "$Q9CMDS/qcpp" -I"$QDEFS" -I"$SRC" "$SRC/$c.c" "$OUT/$c.i"
    "$Q9CMDS/qcir" "@$OUT/$c.i" > "$OUT/$c.ir"
    "$Q9CMDS/qir68k" "$OUT/$c.ir" "$OUT/$c.s68" -native -part
    "$Q9CMDS/qo68k" "$OUT/$c.s68" "$OUT/${c}_o.s68"
    "$Q9CMDS/qr68k" "$OUT/${c}_o.s68" "$OUT/$c.r"
done
"$Q9CMDS/qr68k" "$SRC/q9wm_68k_entry.a" "$OUT/q9wm_68k_entry.r"
"$Q9CMDS/ql68k" "$OUT/q9wm_68k_entry.r" "$OUT/q9wm.r" "$OUT/q9wm_kbd.r" "$OUT/q9wm_gs.r" \
    -O="$OUT/q9wm" -n=q9wm -gu=0.0
echo "module: $OUT/q9wm ($(wc -c < "$OUT/q9wm" | tr -d ' ') bytes)"
