#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_full_image.sh
# Description:  Builds the full Q9 ESP32 flash image (4 MiB, Espressif QEMU or a board): loader,
#               kernel and boot modules, every command of the port and of Q9-Tools that this port
#               builds, the C headers /dd/DEFS/Q9 and the SYS data (tools/image/q9tree.py: SDK files,
#               errmsg, manual pages) on the persistent RBF flash volume. kernel/ports/esp32/pack.py builds
#               the flash image; the volume is then written again by Q9-Tools rbf with Q9Boot at LSN
#               128 (flash 0x20000, read in one piece by the loader). There is no compiler on the
#               ESP32 (RAM). No reference (vendor) software is used.
#               Usage: tools/image/esp32/mk_full_image.sh [output directory]
#               default output: $Q9SDK/DIST/ESP32/QEMU (q9esp32-flash.bin, DD/, DD.manifest)
#               Check: tools/image/esp32/test_full_image.py <out>, kernel/ports/esp32/tests/system_test.py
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
# 26-12-13| 0.11| Kernel build in kernel/ports/esp32                                       | cla
#---------+-----+--------------------------------------------------------------------------+------
# Environment: Q9SDK (required), Q9E_CC (Espressif xtensa-esp32-elf-gcc), Q9_TOOLS (default
#              ../Q9-Tools), Q9_QCC (default ../Q9-QCC), Q9_RBF (RBF image tool: default rbf on PATH,
#              then $Q9_TOOLS/DEVELOPMENT/rbf/rbf); esptool 4.8.1 in kernel/ports/esp32/build/venv
#              (created when missing)
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 2; }
OUT=${1:-$Q9SDK/DIST/ESP32/QEMU}
Q9_TOOLS=${Q9_TOOLS:-$ROOT/../Q9-Tools}
Q9_QCC=${Q9_QCC:-$ROOT/../Q9-QCC}
K=$ROOT/kernel/ports/esp32
W=$(mktemp -d "${TMPDIR:-/tmp}/q9esp32img.XXXXXX")
trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }
[ -n "${Q9E_CC:-}" ] || die "Q9E_CC not set (xtensa-esp32-elf-gcc of the Espressif tool chain)"
export Q9_TOOLS_ROOT="$Q9_TOOLS"
[ "${Q9_SECTOR_SIZE:-512}" = 512 ] || die "Q9_SECTOR_SIZE: this port reads 512-byte sectors only"
RBF=${Q9_RBF:-$(command -v rbf || echo "$Q9_TOOLS/DEVELOPMENT/rbf/rbf")}
[ -x "$RBF" ] || die "RBF image tool not found: $RBF (Q9_RBF)"
PY=$K/build/venv/bin/python
if [ ! -x "$PY" ]; then
    mkdir -p "$K/build" && python3 -m venv "$K/build/venv" && "$K/build/venv/bin/pip" -q install esptool==4.8.1 \
        || die "esptool venv"
fi

# --- 1. kernel, boot modules and commands --------------------------------------------------------
echo "system"
for s in build.py modules.py pack.py; do
    "$PY" "$K/$s" > "$W/$s.log" 2>&1 || { tail -5 "$W/$s.log"; die "$s"; }
done
mkdir -p "$W/cmds"
for p in "$K"/build/modules/*.bin; do        # modules from flash offset 0x220000 on are disk commands
    b=$(basename "$p" .bin); off=$((16#${b%%-*} + 0x10000))
    [ "$off" -ge $((0x230000)) ] && cp "$p" "$W/cmds/${b#*-}"
done
echo "  $(ls "$W/cmds" | wc -l | tr -d ' ') disk commands"

# --- 2. /dd tree and flash image ------------------------------------------------------------------
echo "tree and flash"
: > "$W/startup"                      # empty: the kernel sign-on stays the only banner
PUT=(--put "$K/build/Q9Boot:Q9Boot" --put "$W/startup:SYS/startup")
[ -d "$Q9_QCC/Q9-DEFS/include" ] && PUT+=(--put "$Q9_QCC/Q9-DEFS/include:DEFS/Q9")
python3 "$ROOT/tools/image/q9tree.py" --out "$OUT/DD" --cpu ESP32 --sdk "$Q9SDK" --cmds "$W/cmds" \
    ${PUT[@]+"${PUT[@]}"} --errno "$ROOT/include/q9errno.h" --man "$Q9_TOOLS" --text-cr || die "q9tree.py"
"$RBF" create "$W/volume.img" --format os9-68k --sector-size 512 --size $((8064 * 512)) --label Q9ESP32 \
    --tree "$OUT/DD" --place Q9Boot=128 > /dev/null || die "rbf create"
python3 - "$K/build/q9esp32-flash.bin" "$W/volume.img" "$OUT/q9esp32-flash.bin" <<'PY' || die "flash image"
import sys
flash = bytearray(open(sys.argv[1], 'rb').read())
volume = open(sys.argv[2], 'rb').read()
assert len(flash) == 0x400000 and len(volume) == 0x3f0000
flash[0x10000:0x400000] = volume              # RBF volume above the 64 KiB loader area
open(sys.argv[3], 'wb').write(flash)
PY
echo "done: $OUT (q9esp32-flash.bin, DD/)"
