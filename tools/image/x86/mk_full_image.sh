#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_full_image.sh
# Description:  Builds the full Q9 x86 image for QEMU (pc): q9boot.elf (Multiboot loader) and an
#               RBF IDE disk disk.img (Q9-Tools rbf) with the Q9Boot stream /dd/q9boot (kernel and boot modules),
#               every command of the port and of Q9-Tools that this port builds, the C headers
#               /dd/DEFS/Q9 and the SYS data (tools/image/q9tree.py: SDK files, errmsg, manual
#               pages). There is no native compiler for Q9 x86 yet (QCC x86 does not build loadable
#               modules). No reference (vendor) software is used.
#               Usage: tools/image/x86/mk_full_image.sh [output directory]
#               default output: $Q9SDK/DIST/X86/QEMU (q9boot.elf, disk.img, DD/, DD.manifest)
#               Start: tools/image/x86/run_x86_qemu.sh <out>   Check: tools/image/x86/test_full_image.py <out>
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
# 26-12-13| 0.11| New source layout; commands from q9_commands; disks beyond 256 MiB       | cla
#         |     | (classic RBF with clusters)                                              |
#---------+-----+--------------------------------------------------------------------------+------
# Environment: Q9SDK (required), Q9_TOOLS (default ../Q9-Tools), Q9_QCC (default ../Q9-QCC),
#              Q9_RBF (RBF image tool: rbf on PATH, else $Q9_TOOLS/DEVELOPMENT/rbf/rbf), Q9_DISK_SIZE (16M;
#              classic RBF, larger disks get clusters of several sectors per map bit)
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 2; }
OUT=${1:-$Q9SDK/DIST/X86/QEMU}
Q9_TOOLS=${Q9_TOOLS:-$ROOT/../Q9-Tools}
Q9_QCC=${Q9_QCC:-$ROOT/../Q9-QCC}
SIZE=${Q9_DISK_SIZE:-16M}
W=$(mktemp -d "${TMPDIR:-/tmp}/q9x86img.XXXXXX")
trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }
[ -f "$Q9_TOOLS/ports/common/commands.json" ] || die "Q9-Tools not found: $Q9_TOOLS"
[ "${Q9_SECTOR_SIZE:-512}" = 512 ] || die "Q9_SECTOR_SIZE: this port reads 512-byte sectors only"
RBF=${Q9_RBF:-$(command -v rbf || echo "$Q9_TOOLS/DEVELOPMENT/rbf/rbf")}
[ -x "$RBF" ] || die "RBF image tool not found: $RBF (Q9_RBF)"

# --- 1. kernel, boot modules and commands (the port's own image build) ----------------------------
echo "system"
Q9_TOOLS_ROOT="$Q9_TOOLS" sh "$ROOT/tools/image/x86/mk_x86_image.sh" "$W/x86" > "$W/system.log" 2>&1 \
    || { tail -5 "$W/system.log"; die "mk_x86_image.sh"; }
mkdir -p "$W/cmds"
for n in q9sh login tsmon $(python3 -c "import sys; sys.path.insert(0, sys.argv[1]); from q9_commands import commands; print(' '.join(commands(native=False)))" \
        "$Q9_TOOLS/ports/common"); do
    cp "$W/x86/cmds/$n" "$W/cmds/$n" || die "command $n missing"
done
echo "  $(ls "$W/cmds" | wc -l | tr -d ' ') commands"

# --- 2. /dd tree and RBF disk ---------------------------------------------------------------------
echo "tree and disk"
mkdir -p "$W/sys"
printf '* Q9-OS/x86 startup procedure\nlist /dd/SYS/motd\ndate\necho Q9-OS/x86 startup complete\n' > "$W/sys/startup"
printf '# user,pass,grp.usr,prio,execdir,datadir,shell\nroot,,0.0,128,/dd/CMDS,/dd,q9sh\nguest,q9,0.10,128,/dd/CMDS,/dd,q9sh\n' \
    > "$W/sys/password"
PUT=(--put "$W/sys/startup:SYS/startup" --put "$W/sys/password:SYS/password")
[ -d "$Q9_QCC/Q9-DEFS/include" ] && PUT+=(--put "$Q9_QCC/Q9-DEFS/include:DEFS/Q9")
python3 "$ROOT/tools/image/q9tree.py" --out "$OUT/DD" --cpu X86 --sdk "$Q9SDK" --cmds "$W/cmds" \
    ${PUT[@]+"${PUT[@]}"} --put "$W/x86/q9boot:q9boot" --errno "$ROOT/include/q9errno.h" \
    --man "$Q9_TOOLS" --text-cr || die "q9tree.py"
# classic big-endian RBF with 512-byte sectors (manager/rbf/rbf_common); rbf create picks the cluster
rm -f "$OUT/disk.img"
"$RBF" create "$OUT/disk.img" --format os9-68k --sector-size 512 --size "$SIZE" --label Q9X86 \
    --tree "$OUT/DD" > /dev/null || die "rbf create"
cp "$W/x86/q9boot.elf" "$OUT/q9boot.elf" || die "q9boot.elf"
echo "done: $OUT (q9boot.elf, disk.img, DD/)"
