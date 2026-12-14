#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_full_image.sh
# Description:  Builds the full Q9 ARM64 image for QEMU virt with /dd as a DHF host directory:
#               boot loader q9boot.elf (kernel and boot modules), every system command of this
#               port, every Q9-Tools command that QCC builds for Q9 ARM64, the native compiler
#               (qcc and its stages, qmake, headers, C library, qcc.conf) and the SYS data
#               (tools/image/q9tree.py: SDK files, errmsg, manual pages). Commands that the port
#               builds itself stay in /dd/CMDS; the QCC builds of the same commands go to
#               /dd/CMDS_QCC. No reference (vendor) software is used.
#               Usage: tools/image/arm64/mk_full_image.sh [output directory]
#               default output: $Q9SDK/DIST/ARM64/QEMU (q9boot.elf, DD/, DD.manifest)
#               Start: Q9-Flux/Q9-Flux-PI400/bin/flux-q9-arm64 --root <out>/DD --image <out>/q9boot.elf
#               Check: tools/image/arm64/test_full_image.py <out>
# Owner:        afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-12| 0.10| Initial version                                                          | afoe
# 26-12-13| 0.11| Kernel build in kernel/ports/arm64                                       | cla
#---------+-----+--------------------------------------------------------------------------+------
# Environment: Q9SDK (required), Q9_TOOLS (default ../Q9-Tools), Q9_QCC (default ../Q9-QCC),
#              LLVM_BIN (default /opt/homebrew/opt/llvm/bin)
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 2; }
OUT=${1:-$Q9SDK/DIST/ARM64/QEMU}
Q9_TOOLS=${Q9_TOOLS:-$ROOT/../Q9-Tools}
Q9_QCC=${Q9_QCC:-$ROOT/../Q9-QCC}
LLVM_BIN=${LLVM_BIN:-/opt/homebrew/opt/llvm/bin}
CPU=cortex-a72
W=$(mktemp -d "${TMPDIR:-/tmp}/q9arm64img.XXXXXX")
trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }
[ -d "$Q9_TOOLS/SYSTEM" ] || die "Q9-Tools not found: $Q9_TOOLS"
[ -d "$Q9_QCC/Q9-QCC" ] || die "Q9-QCC not found: $Q9_QCC"

# --- 1. kernel, boot modules and port commands (DHF /dd) -----------------------------------------
echo "system (DHF)"
KB=$ROOT/kernel/ports/arm64/build/dhf-full
PATH="$LLVM_BIN:$PATH" Q9A_MMU=identity Q9A_DHF=1 Q9A_DD_CONFIG=driver/remote/dhf/desc/dd.json \
    Q9A_EXTRA_DEVICES=driver/remote/dhf/desc/h1.json:driver/remote/dwio/desc/h0.json \
    Q9_TOOLS_ROOT="$Q9_TOOLS" sh "$ROOT/kernel/ports/arm64/build.sh" "$KB" > "$W/system.log" 2>&1 \
    || { tail -5 "$W/system.log"; die "kernel/ports/arm64/build.sh"; }
RD=$KB/rootfs/DD

# --- 2. compiler: host qcc, ARM64 back end, C library --------------------------------------------
echo "compiler"
( cd "$Q9_QCC/Q9-QCC" && make ) > "$W/qcc.log" 2>&1 || die "Q9-QCC/Q9-QCC make"
B=$Q9_QCC/Q9-BACKEND-ARM64
mkdir -p "$B"/q9-{qirarm64,qoarm64,qrarm64,qlarm64}/build
clang -x c -std=c89 -O2 -Wall -Wextra -Wno-builtin-requires-header -o "$B/q9-qirarm64/build/qirarm64" \
    "$B/q9-qirarm64/src/qcc_arm64_backend_c.cpp" && \
clang -std=c11 -O2 -Wall -Wextra -o "$B/q9-qoarm64/build/qoarm64" "$B/q9-qoarm64/src/qoarm64.c" && \
clang -std=c11 -O2 -Wall -Wextra -I"$B/include" -o "$B/q9-qrarm64/build/qrarm64" "$B/q9-qrarm64/src/qrarm64.c" && \
clang -std=c11 -O2 -Wall -Wextra -I"$B/include" -o "$B/q9-qlarm64/build/qlarm64" "$B/q9-qlarm64/src/qlarm64.c" \
    || die "ARM64 back end"
( cd "$Q9_QCC/Q9-QCLIB/arm64" && make ) > "$W/qclib.log" 2>&1 || { tail -3 "$W/qclib.log"; die "ARM64 qclib"; }
mkdir -p "$W/qcc"
bash "$Q9_QCC/tools/install_arm64_image.sh" "$W/qcc" "$CPU" > "$W/install.log" 2>&1 \
    || { grep FAILED "$W/install.log"; echo "  warning: not every compiler tool built (see above)"; }
grep -E '^\s+q[a-z0-9]+ +ok' "$W/install.log" | awk '{printf "  %s", $1} END {print ""}'

# --- 3. Q9-Tools with QCC for Q9 ARM64 ------------------------------------------------------------
echo "Q9-Tools (QCC, Q9 ARM64)"
mkdir -p "$W/tools" "$W/tools_new" "$W/tools_qcc" "$W/tlog"
ok=0; failed=""
for mk in "$Q9_TOOLS"/{SYSTEM,UNIX,NETWORK,DEVELOPMENT,AI}/*/q9makefile; do
    [ -f "$mk" ] || continue
    d=$(dirname "$mk"); t=$(basename "$d")
    [ "$t" = xiz ] && continue                     # 68k assembler part
    mod=$(sed -n 's/^MODULE *= *//p' "$mk" | head -1); [ -n "$mod" ] || mod=$t
    src=$(sed -n 's/^SOURCE *= *//p' "$mk" | head -1); [ -n "$src" ] || src=$t.c
    case "$src" in *' '*) failed="$failed $mod"; continue;; esac
    [ -f "$d/$src" ] || { failed="$failed $mod"; continue; }
    if ( cd "$Q9_QCC/Q9-QCC" && ./build/qcc --target Q9-ARM64 -mcpu=$CPU --stack 64K -I"$d" \
            -I"$d/../common" -o "$W/tools/$mod" "$d/$src" ) > "$W/tlog/$mod.log" 2>&1; then
        ok=$((ok + 1))
        if [ -e "$RD/CMDS/$mod" ]; then cp "$W/tools/$mod" "$W/tools_qcc/"; else cp "$W/tools/$mod" "$W/tools_new/"; fi
    else
        failed="$failed $mod"
    fi
done
echo "  built: $ok; not built:$failed"

# --- 4. /dd tree ----------------------------------------------------------------------------------
echo "tree"
mkdir -p "$OUT"
PUT=()
for p in DEFS/Q9 LIBS/Q9 SYS/qcc.conf SYS/MAN; do [ -e "$W/qcc/$p" ] && PUT+=(--put "$W/qcc/$p:$p"); done
python3 "$ROOT/tools/image/q9tree.py" --out "$OUT/DD" --cpu ARM64 --sdk "$Q9SDK" \
    --cmds "$RD/CMDS" --cmds "$W/tools_new" --cmds "$W/qcc/CMDS" --cmds-qcc "$W/tools_qcc" \
    ${PUT[@]+"${PUT[@]}"} --put "$RD/q9boot:q9boot" --put "$RD/init.mod:init.mod" \
    --errno "$ROOT/include/q9errno.h" --man "$Q9_TOOLS" || die "q9tree.py"
cp "$KB/q9boot.elf" "$OUT/q9boot.elf" || die "q9boot.elf"
echo "done: $OUT (q9boot.elf, DD/)"
