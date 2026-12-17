#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         build.sh
#
# Description:  Builds the C Q9 window/framebuffer graphics driver module q9wdrv for 68k using the QCC toolchain.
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

"$Q9CMDS/qcpp" -I"$QDEFS" -I"$here" -I"$here/../include" "$here/q9wdrv.c" "$OUT/q9wdrv.i"
"$Q9CMDS/qcir" "@$OUT/q9wdrv.i" > "$OUT/q9wdrv.ir"
"$Q9CMDS/qir68k" "$OUT/q9wdrv.ir" "$OUT/q9wdrv.s68" -native -part
"$Q9CMDS/qo68k" "$OUT/q9wdrv.s68" "$OUT/q9wdrv_o.s68"
"$Q9CMDS/qr68k" "$OUT/q9wdrv_o.s68" "$OUT/q9wdrv.r"
"$Q9CMDS/qr68k" "$here/q9wdrv_68k_entry.a" "$OUT/q9wdrv_68k_entry.r"
"$Q9CMDS/ql68k" "$OUT/q9wdrv_68k_entry.r" "$OUT/q9wdrv.r" \
    -O="$OUT/q9wdrv" -n=q9wdrv -gu=0.0
echo "module: $OUT/q9wdrv ($(wc -c < "$OUT/q9wdrv" | tr -d ' ') bytes)"
