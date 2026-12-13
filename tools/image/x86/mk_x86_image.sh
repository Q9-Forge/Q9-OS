#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         mk_x86_image.sh
#
# Description:  Builds a pure Q9 x86 image (Q9Boot module stream + Multiboot loader + disk.img +
#               bootfile.manifest) exclusively from Q9-OS components (zero third-party/reference
#               binaries): kernel and platform system modules, init, term, null, pipe, dd,
#               ioman_x86, scf_x86, sc16550_x86, null_x86, pipe_x86, rbf_x86, rbata, sysgo, q9sh,
#               echo, mdir,
#               mfree, procs, dir, list, copy, del, makdir, and disk-resident /dd/CMDS/hello.
# Owner:        gud / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
# 26-12-07| 0.11| Add pipeman, rbf, ata, file commands, and RBF disk.img (step 2)          | gud
# 26-12-07| 0.12| Add disk-resident ident, date, tmode, login, tsmon to disk.img (step 3)  | gud
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh tools/image/x86/mk_x86_image.sh [output-directory]
# Environment:
#   Q9X_VARIANT       kernel variant: release (default) or test
#   Q9X_SYSGO_PARAMS  parameter string in init for sysgo (default: "", "once" for smoke test)
#   Q9X_TRACE         set to 1 to enable failing-syscall trace in kernel_x86
set -eu

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/kernel_x86
outdir=${1:-"$here/build"}
variant=${Q9X_VARIANT:-release}
sysgo_params=${Q9X_SYSGO_PARAMS:-}

[ -d /opt/homebrew/bin ] && PATH="/opt/homebrew/bin:$PATH"
[ -d /opt/homebrew/opt/llvm/bin ] && PATH="$PATH:/opt/homebrew/opt/llvm/bin"
if [ -n "${Q9X_CC:-}" ]; then
    cc=$Q9X_CC
elif [ "$(uname -s)" = Darwin ]; then
    cc=$(xcrun --find clang)
else
    cc=clang
fi
ld=${Q9X_LD:-ld.lld}

mkdir -p "$outdir/kernel" "$outdir/ioman" "$outdir/scf" "$outdir/sc16550" \
    "$outdir/nuldrv" "$outdir/pipe" "$outdir/rbf" "$outdir/rbata" "$outdir/cmds" "$outdir/cfg"

echo "=== [1/8] kernel_x86 ($variant) ==="
Q9X_VARIANT="$variant" Q9X_BOOTLOADER=1 sh "$kernel/build.sh" "$outdir/kernel" > "$outdir/kernel.log" 2>&1 \
    || { tail -20 "$outdir/kernel.log"; exit 1; }
cp "$outdir/kernel/q9kernel.elf" "$outdir/q9kernel.elf"
modfix="$outdir/kernel/q9x86_modfix"
# The output directory is reused between builds.  Refresh each sub-build's cached
# helper so every module receives the current CRC-24 trailer, not a stale parity-only one.
for module_dir in ioman scf sc16550 nuldrv pipe rbf rbata cmds; do
    cp "$modfix" "$outdir/$module_dir/q9x86_modfix"
done

echo "=== [2/8] ioman_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/ioman" sh "$repo/ioman/ioman_x86/build.sh"

echo "=== [3/8] scf_x86 + sc16550_x86 + null_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/scf" sh "$repo/manager/scf/scf_x86/build.sh"
CC="$cc" LD="$ld" OUT="$outdir/sc16550" sh "$repo/driver/scf/sc16550_x86/build.sh"
CC="$cc" LD="$ld" OUT="$outdir/nuldrv" sh "$repo/driver/scf/null/null_x86/build.sh"

echo "=== [4/8] pipe_x86 ==="
CC="$cc" LD="$ld" OUT="$outdir/pipe" sh "$repo/manager/pipe/pipe_x86/build.sh"

echo "=== [5/8] rbf_x86 + rbata ==="
CC="$cc" LD="$ld" OUT="$outdir/rbf" sh "$repo/manager/rbf/rbf_x86/build.sh"
CC="$cc" LD="$ld" OUT="$outdir/rbata" sh "$repo/driver/block/ata/x86/build.sh"

echo "=== [6/8] session programs + canonical Q9-Tools ==="
CC="$cc" LD="$ld" OUT="$outdir/cmds" sh "$repo/cmds/x86/build.sh"

echo "=== [7/8] init + device descriptors (term, n0, pipe, dd) ==="
asflags="--target=i386-unknown-none-elf -march=i386 -I$kernel -I$kernel/tests/modules"

build_asm_mod() {
    name=$1
    src=$2
    extra=${3:-}
    # shellcheck disable=SC2086
    "$cc" $asflags $extra -include "$here/image_defaults.h" -c "$src" -o "$outdir/cfg/$name.o"
    "$ld" -m elf_i386 --oformat=binary --image-base=0 -Ttext=0 -e mod_start \
        -o "$outdir/cfg/$name" "$outdir/cfg/$name.o"
    "$modfix" "$outdir/cfg/$name"
}

build_asm_mod reboot "${Q9_TOOLS_ROOT:-$repo/../Q9-Tools}/SYSTEM/reboot/x86/reboot.S" "-I$repo/include"
build_asm_mod init "$here/../common/init.S" "-DQ9_INIT_RTC=\"rtcpc\" -DQ9X_SYSGO_PARAMS=\"$sysgo_params\""
build_asm_mod platform "$kernel/platform.S"
CC="$cc" LD="$ld" sh "$here/build_module.sh" "$repo/driver/rtc/pc_x86" rtcpc "$outdir/rtcpc" "$modfix"
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    build_asm_mod term "$here/../common/desc_term.S" '-DQ9_TERM_PORT=0xb8000 -DQ9_TERM_DRIVER="scpc"'
    # Only w2..w4 enter the boot stream. The game distribution loads
    # the remaining descriptors as a group from disk on demand.
    for n in $(seq 2 20); do
        build_asm_mod "w$n" "$here/../common/desc_term.S" "-DQ9_TERM_NAME=\"w$n\" -DQ9_TERM_PORT=0xb8000 -DQ9_TERM_DRIVER=\"scpc\" -DQ9_TERM_UNIT=$((n-1))"
    done
    build_asm_mod snd "$here/../common/desc_snd.S" '-DQ9_SOUND_DRIVER="sndhda"'
    sound_module() {
        CC="$cc" LD="$ld" Q9X_PIC_ENTRY="$repo/$3.S" \
            sh "$here/build_module.sh" "$repo/$1" "$2" "$outdir/$2" "$modfix" \
            -I"$kernel/../kernel_common/native" -I"$kernel/port" -I"$repo/driver/sound/pc_x86" -Os
    }
    sound_module manager/sound/service sndfm manager/sound/service/entry
    sound_module manager/sound sndmix manager/sound/service/sndmix
    sound_module driver/sound/hda sndhda driver/sound/pc_x86/entry
    build_asm_mod t0 "$here/../common/desc_term.S" '-DQ9_TERM_NAME="t0"'
    CC="$cc" LD="$ld" Q9X_PIC_ENTRY="$here/winman.S" sh "$here/build_module.sh" \
        "$repo/driver/video/winman" winman "$outdir/winman" "$modfix"
    CC="$cc" LD="$ld" Q9X_PIC_ENTRY="$repo/driver/usb/pc_x86/entry.S" \
        Q9X_EXTRA_SOURCES="driver/usb/xhci/xhci.c driver/usb/host/bus.c driver/usb/host/keyboard.c" \
        sh "$here/build_module.sh" "$repo/driver/usb/pc_x86" usbpc "$outdir/usbpc" "$modfix"
    CC="$cc" LD="$ld" sh "$repo/driver/scf/pc_x86/build.sh" "$outdir/scpc" "$modfix"
else
    build_asm_mod term "$here/../common/desc_term.S"
fi
build_asm_mod null "$here/../common/desc_n0.S"
build_asm_mod pipe "$here/../common/desc_pipe.S"
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    # The BIOS loader places /dd between its own image and the boot stream.
    build_asm_mod dd "$here/../common/desc_dd.S" '-DQ9_DD_PORT=0x210000 -DQ9_DD_DRIVER="rbram"'
    CC="$cc" LD="$ld" Q9X_MODULE_ENTRY="$repo/driver/block/mapped/x86/entry.S" sh "$here/build_module.sh" "$repo/driver/block/mapped/common" mapped "$outdir/ram" "$modfix" \
        -DQ9_MAPPED_SECTORS=4096 -DQ9_MAPPED_BASE=0x210000
    CC="$cc" LD="$ld" sh "$here/build_module.sh" "$repo/driver/block/ahci/pc" rbahci "$outdir/ahci" "$modfix"
    for n in 0 1 2 3 4 5; do
        build_asm_mod "hd$n" "$here/../common/desc_dd.S" "-DQ9_DD_NAME=\"hd$n\" -DQ9_DD_UNIT=$n -DQ9_DD_PORT=$((n+1)) -DQ9_DD_DRIVER=\"rbahci\" -DQ9_DD_MODE=1"
    done
    CC="$cc" LD="$ld" sh "$repo/manager/fatfm/service/build.sh" "$outdir/fatfm" "$modfix"
    build_asm_mod ram "$here/../common/desc_dd.S" '-DQ9_DD_NAME="ram" -DQ9_DD_PORT=0x210000 -DQ9_DD_UNIT=0 -DQ9_DD_DRIVER="rbram" -DQ9_DD_MODE=0x87'
    build_asm_mod q9 "$here/../common/desc_dd.S" '-DQ9_DD_NAME="q9" -DQ9_DD_FM="fatfm" -DQ9_DD_PORT=1 -DQ9_DD_UNIT=32 -DQ9_DD_DRIVER="rbahci" -DQ9_DD_MODE=0x87'
    cp "$outdir/ram/mapped" "$outdir/cfg/rbram"
else
    build_asm_mod dd "$here/../common/desc_dd.S"
fi

bootfile="$outdir/bootfile"
manifest="$outdir/bootfile.manifest"
: > "$bootfile"
: > "$manifest"

append_mod() {
    file=$1
    src=$2
    sz=$(wc -c < "$file" | tr -d ' ')
    cat "$file" >> "$bootfile"
    printf '%-14s %7s  %s\n' "$(basename "$file")" "$sz" "$src" >> "$manifest"
}

append_mod "$outdir/cfg/platform"    "kernel/kernel_x86/platform.S"
append_mod "$outdir/rtcpc/rtcpc"    "driver/rtc/pc_x86"
append_mod "$outdir/cfg/init"        "tools/image/common/init.S"
append_mod "$outdir/ioman/ioman"     "ioman/ioman_x86"
append_mod "$outdir/scf/scf"         "manager/scf/scf_x86"
append_mod "$outdir/sc16550/sc16550" "driver/scf/sc16550_x86"
append_mod "$outdir/nuldrv/nuldrv"       "driver/scf/null/null_x86"
append_mod "$outdir/pipe/pipeman"    "manager/pipe/pipe_x86"
append_mod "$outdir/rbf/rbf"         "manager/rbf/rbf_x86"
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    append_mod "$outdir/winman/winman" "driver/video/winman"
    append_mod "$outdir/sndfm/sndfm" "manager/sound/service"
    append_mod "$outdir/sndmix/sndmix" "manager/sound"
    append_mod "$outdir/sndhda/sndhda" "driver/sound/hda"
    append_mod "$outdir/cfg/snd" "tools/image/common/desc_snd.S"
    append_mod "$outdir/usbpc/usbpc" "driver/usb/pc_x86"
    append_mod "$outdir/scpc/scpc" "driver/scf/pc_x86"
    for n in 2 3 4; do
        append_mod "$outdir/cfg/w$n" "tools/image/common/desc_term.S"
    done
    append_mod "$outdir/cfg/t0" "tools/image/common/desc_term.S"
    append_mod "$outdir/fatfm/fatfm" "manager/fatfm"
    append_mod "$outdir/cfg/ram" "tools/image/common/desc_dd.S"
    append_mod "$outdir/cfg/q9" "tools/image/common/desc_dd.S"
    append_mod "$outdir/ahci/rbahci" "driver/block/ahci"
    for n in 0 1 2 3 4 5; do
        append_mod "$outdir/cfg/hd$n" "tools/image/common/desc_dd.S"
    done
    append_mod "$outdir/cfg/rbram" "driver/block/mapped"
else
    append_mod "$outdir/rbata/rbata" "driver/block/ata/x86"
fi
append_mod "$outdir/cfg/term"        "tools/image/common/desc_term.S"
append_mod "$outdir/cfg/null"          "tools/image/common/desc_n0.S"
append_mod "$outdir/cfg/pipe"        "tools/image/common/desc_pipe.S"
append_mod "$outdir/cfg/dd"          "tools/image/common/desc_dd.S"
append_mod "$outdir/cmds/sysgo"      "cmds/common/sysgo.c"
cat "$outdir/kernel/kernel.mod" "$bootfile" > "$outdir/q9boot"
CC="$cc" LD="$ld" sh "$kernel/q9boot/build.sh" "$outdir"
echo "=== [8/8] RBF IDE disk image (disk.img with /dd/CMDS + /dd/SYS) ==="
python3 - "$repo" "$outdir" <<'PYTHON'
import json, os, subprocess, sys
from pathlib import Path
repo, out = map(Path, sys.argv[1:])
tools = Path(os.environ.get('Q9_TOOLS_ROOT', repo.parent / 'Q9-Tools'))
sys.path.insert(0, str(tools / 'ports/common'))
from q9_commands import commands
names = ['q9sh', 'login', 'tsmon', *commands(native=False)]
args = [sys.executable, str(repo / 'tools/image/x86/mk_rbf_disk.py'), '-o', str(out / 'disk.img'),
        '--q9boot', str(out / 'q9boot')]
if os.getenv('Q9X_USB_BOOT') == '1':
    names.extend(['merge', 'diskinfo', 'q9format', 'ddsync'])
    args += ['--usb-layout', '--serial-shell', '--console-font', str(repo/'driver/video/winman/fonts/console.fnt')]
for name in names:
    args += ['--cmd', str(out / 'cmds' / name) + ':' + name]
args += ['--cmd', str(out / 'cfg/reboot') + ':reboot']
subprocess.run(args, check=True)
PYTHON

echo "Built pure Q9 x86 image:"
echo "  kernel:   $outdir/q9kernel.elf ($variant)"
echo "  bootfile: $bootfile ($(wc -c < "$bootfile" | tr -d ' ') bytes, $(wc -l < "$manifest" | tr -d ' ') Q9 modules)"
echo "  q9boot:   $outdir/q9boot.elf (Multiboot bootstrap loader)"
echo "  Q9Boot:   $outdir/q9boot (kernel module + boot modules)"
echo "  disk:     $outdir/disk.img ($(wc -c < "$outdir/disk.img" | tr -d ' ') bytes, RBF)"
echo "  manifest: $manifest"

if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    Q9X_CC="$cc" Q9X_LD="$ld" python3 "$here/pack_usb.py" "$outdir"
fi
