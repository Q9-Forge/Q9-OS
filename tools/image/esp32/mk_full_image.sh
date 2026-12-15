#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_full_image.sh
# Description:  Builds the full Q9 ESP32 flash image (4 MiB, Espressif QEMU or a board): loader,
#               kernel and boot modules, every command of the port and of Q9-Tools that this port
#               builds, the C headers /dd/DEFS/Q9 and the SYS data (tools/image/q9tree.py: SDK files,
#               errmsg, manual pages). Both image variants reserve the same aligned RBF banks
#               through flash_layout.boot_volume. There is no compiler on the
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
#              ../Q9-Tools), Q9_QCC (default ../Q9-QCC), esptool 4.8.1 in kernel/ports/esp32/build/venv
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
PYTHONPATH="$K:$ROOT/tools/image/common" python3 - "$K/build/q9esp32-flash.bin" "$OUT" <<'PYTHON' || die "flash image"
from pathlib import Path
import sys
from flash_layout import VOLUME_OFFSET, boot_volume

out = Path(sys.argv[2])
root = out/'DD'
disk = boot_volume((root/'Q9Boot').read_bytes())

def populate(folder, parent):
    for path in sorted(folder.iterdir()):
        if folder == root and path.name == 'Q9Boot':
            continue
        if len(path.name.encode('ascii')) > 28:
            raise ValueError(f'RBF name too long: {path}')
        if path.is_dir():
            populate(path, disk.mkdir(parent, path.name))
        else:
            disk.add_file(parent, path.name, path.read_bytes(), att=0x2d if folder == root/'CMDS' else 0x3f)

populate(root, disk.root_fd)
flash = bytearray(Path(sys.argv[1]).read_bytes())
flash[VOLUME_OFFSET:VOLUME_OFFSET+len(disk.img)] = disk.img
(out/'q9esp32-flash.bin').write_bytes(flash)
PYTHON
echo "done: $OUT (q9esp32-flash.bin, DD/)"
