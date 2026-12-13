#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_full_image.sh
# Description:  Builds the full Q9 RV64 image for QEMU virt with /dd as a DriveWire RFM host
#               directory: q9riscv64.elf (kernel and boot modules), every command of the port and of
#               Q9-Tools that this port builds, the C headers /dd/DEFS/Q9 and the SYS data
#               (tools/image/q9tree.py: SDK files, errmsg, manual pages). There is no compiler for
#               Q9 RV64 yet. No reference (vendor) software is used.
#               With the Homebrew tool chain (riscv64-elf-gcc without newlib headers) the build
#               adds the freestanding headers of Q9-Tools behind every other include directory.
#               Usage: tools/image/riscv64/mk_full_image.sh [output directory]
#               default output: $Q9SDK/DIST/RV64/QEMU (q9riscv64.elf, RFM/DD/, RFM/DD.manifest)
#               Check: tools/image/riscv64/test_full_image.py <out>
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
# 26-12-13| 0.11| Kernel build in kernel/ports/riscv64; init is a boot module (no init.mod) | cla
#---------+-----+--------------------------------------------------------------------------+------
# Environment: Q9SDK (required), Q9_TOOLS (default ../Q9-Tools), Q9_QCC (default ../Q9-QCC),
#              Q9R_CC/Q9R_LD/Q9R_OBJCOPY/Q9R_NM (default: Homebrew riscv64-elf-*, ld.lld)
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 2; }
OUT=${1:-$Q9SDK/DIST/RV64/QEMU}
Q9_TOOLS=${Q9_TOOLS:-$ROOT/../Q9-Tools}
Q9_QCC=${Q9_QCC:-$ROOT/../Q9-QCC}
W=$(mktemp -d "${TMPDIR:-/tmp}/q9rv64img.XXXXXX")
trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }
[ -d "$Q9_TOOLS/ports/riscv64" ] || die "Q9-Tools with ports/riscv64 not found: $Q9_TOOLS"

if [ -z "${Q9R_CC:-}" ]; then
    command -v riscv64-elf-gcc > /dev/null || die "riscv64-elf-gcc not found (set Q9R_CC)"
    # separate copies: gcc drops an -I directory that is also given as a system directory
    mkdir -p "$W/inc" && cp "$Q9_TOOLS"/ports/common/include/*.h "$W/inc/"
    printf '#!/bin/sh\nexec riscv64-elf-gcc -idirafter "%s" "$@"\n' "$W/inc" > "$W/cc" && chmod +x "$W/cc"
    export Q9R_CC="$W/cc"
fi
export Q9R_LD=${Q9R_LD:-ld.lld} Q9R_OBJCOPY=${Q9R_OBJCOPY:-riscv64-elf-objcopy} Q9R_NM=${Q9R_NM:-riscv64-elf-nm}
export Q9_TOOLS_ROOT="$Q9_TOOLS"

# --- 1. kernel, boot modules and commands --------------------------------------------------------
echo "system"
sh "$ROOT/kernel/ports/riscv64/build.sh" "$W/b" > "$W/system.log" 2>&1 \
    || { grep -m3 error "$W/system.log"; die "kernel/ports/riscv64/build.sh"; }
echo "  $(ls "$W/b/rootfs/DD/CMDS" | wc -l | tr -d ' ') disk commands"

# --- 2. /dd tree ----------------------------------------------------------------------------------
echo "tree"
PUT=()
[ -d "$Q9_QCC/Q9-DEFS/include" ] && PUT+=(--put "$Q9_QCC/Q9-DEFS/include:DEFS/Q9")
python3 "$ROOT/tools/image/q9tree.py" --out "$OUT/RFM/DD" --cpu RISCV64 --sdk "$Q9SDK" \
    --cmds "$W/b/rootfs/DD/CMDS" ${PUT[@]+"${PUT[@]}"} \
    --errno "$ROOT/include/q9errno.h" --man "$Q9_TOOLS" || die "q9tree.py"
cp "$W/b/q9riscv64.elf" "$OUT/q9riscv64.elf" || die "q9riscv64.elf"
echo "done: $OUT (q9riscv64.elf, RFM/DD/)"
