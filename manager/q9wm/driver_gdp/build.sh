#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the C GDP framebuffer driver module q9gdp for 68k using the QCC toolchain.
# Owner:        afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#--------------------------------------------------------------------------------------------------
set -e
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$Q9SDK" ]; then
    echo "Set Q9SDK to the Q9 SDK directory" >&2
    exit 1
fi
Q9CMDS=${Q9CMDS:-$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN}
QDEFS=${QDEFS:-$Q9SDK/Q9/68K/DEFS/QCC}
OUT=${OUT:-$here/build}
mkdir -p "$OUT"

"$Q9CMDS/qcpp" -I"$QDEFS" -I"$here" -I"$here/../include" "$here/q9gdp.c" "$OUT/q9gdp.i"
"$Q9CMDS/qcir" "@$OUT/q9gdp.i" > "$OUT/q9gdp.ir"
"$Q9CMDS/qir68k" "$OUT/q9gdp.ir" "$OUT/q9gdp.s68" -native -part
"$Q9CMDS/qo68k" "$OUT/q9gdp.s68" "$OUT/q9gdp_o.s68"
"$Q9CMDS/qr68k" "$OUT/q9gdp_o.s68" "$OUT/q9gdp.r"
"$Q9CMDS/qr68k" "$here/q9gdp_68k_entry.a" "$OUT/q9gdp_68k_entry.r"
"$Q9CMDS/ql68k" "$OUT/q9gdp_68k_entry.r" "$OUT/q9gdp.r" \
    -O="$OUT/q9gdp" -n=q9gdp -gu=0.0
echo "module: $OUT/q9gdp ($(wc -c < "$OUT/q9gdp" | tr -d ' ') bytes)"
