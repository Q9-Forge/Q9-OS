#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         mk_x86_image.sh
#
# Description:  Builds a pure Q9 x86 image (Q9Boot module stream + Multiboot loader + disk.img +
#               bootfile.manifest) exclusively from Q9-OS components (zero third-party/reference
#               binaries): kernel and platform system modules, init, term, null, pipe, disk,
#               ioman, scf, sc16550, nuldrv, pipeman, rbf, rbata, sysgo, q9sh,
#               echo, mdir,
#               mfree, procs, dir, list, copy, del, makdir, and disk-resident /dd/CMDS/hello.
# Owner:        gud / afoe
# Version:      0.14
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
# 26-12-13| 0.13| RBF file manager module is rbf32                                          | cla
# 26-12-13| 0.14| Shared module builds: rbf from rbf_common in the file rbf32 (module rbf)  | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: sh tools/image/x86/mk_x86_image.sh [output-directory]
# Environment:
#   Q9X_VARIANT       kernel variant: release (default) or test
#   Q9X_SYSGO_PARAMS  parameter string in init for sysgo (default: "", "once" for smoke test)
#   Q9X_TRACE         set to 1 to enable failing-syscall trace in the x86 kernel
set -eu

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
kernel=$repo/kernel/ports/x86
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
    "$outdir/nuldrv" "$outdir/pipe" "$outdir/rbf32" "$outdir/rbata" "$outdir/cmds" "$outdir/cfg"

echo "=== [1/8] the x86 kernel ($variant) ==="
Q9X_VARIANT="$variant" Q9X_BOOTLOADER=1 sh "$kernel/build.sh" "$outdir/kernel" > "$outdir/kernel.log" 2>&1 \
    || { tail -20 "$outdir/kernel.log"; exit 1; }
cp "$outdir/kernel/q9kernel.elf" "$outdir/q9kernel.elf"
modfix="$outdir/kernel/q9x86_modfix"
# The output directory is reused between builds.  Refresh each sub-build's cached
# helper so every module receives the current CRC-24 trailer, not a stale parity-only one.
for module_dir in ioman scf sc16550 nuldrv pipe rbf32 rbata cmds; do
    cp "$modfix" "$outdir/$module_dir/q9x86_modfix"
done

echo "=== [2/8] ioman ==="
CC="$cc" LD="$ld" OUT="$outdir/ioman" sh "$here/build_ioman.sh"

echo "=== [3/8] scf + sc16550 + nuldrv ==="
CC="$cc" LD="$ld" OUT="$outdir/scf" sh "$here/build_manager.sh" scf
CC="$cc" LD="$ld" OUT="$outdir/sc16550" sh "$here/build_char.sh" sc16550
CC="$cc" LD="$ld" OUT="$outdir/nuldrv" sh "$here/build_char.sh" nuldrv

echo "=== [4/8] pipeman ==="
CC="$cc" LD="$ld" OUT="$outdir/pipe" sh "$here/build_manager.sh" pipe

echo "=== [5/8] rbf (file rbf32) + rbata ==="
CC="$cc" LD="$ld" OUT="$outdir/rbf32" sh "$here/build_manager.sh" rbf
CC="$cc" LD="$ld" OUT="$outdir/rbata" sh "$here/build_block.sh" rbata

echo "=== [6/8] session programs + canonical Q9-Tools ==="
CC="$cc" LD="$ld" OUT="$outdir/cmds" sh "$here/build_commands.sh"

echo "=== [7/8] init + device descriptors (term, n0, pipe, disk) ==="
asflags="--target=i386-unknown-none-elf -march=i386 -I$kernel -I$repo/kernel/core -I$repo/kernel/paramblock"

python3 "$here/../common/scf_options.py" "$outdir/cfg/scf_options.inc"

build_asm_mod() {
    name=$1
    src=$2
    extra=${3:-}
    # shellcheck disable=SC2086
    "$cc" $asflags -I"$outdir/cfg" $extra -include "$here/image_defaults.h" -c "$src" -o "$outdir/cfg/$name.o"
    "$ld" -m elf_i386 --oformat=binary --image-base=0 -Ttext=0 -e mod_start \
        -o "$outdir/cfg/$name" "$outdir/cfg/$name.o"
    "$modfix" "$outdir/cfg/$name"
}

build_asm_mod init "$here/../common/init.S" "-DQ9_INIT_RTC=\"rtcpc\" -DQ9X_SYSGO_PARAMS=\"$sysgo_params\""
build_asm_mod platform "$kernel/platform.S"
CC="$cc" LD="$ld" sh "$here/build_module.sh" "$repo/driver/rtc/pc_x86" rtcpc "$outdir/rtcpc" "$modfix"
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    build_asm_mod term "$here/../common/desc_term.S" '-DQ9_TERM_PORT=0xb8000 -DQ9_TERM_DRIVER="scpc"'
    window_units=$(PYTHONPATH="$repo/tools" python3 -c 'from q9build.device_descriptor import BOOT_WINDOW_UNITS; print(*BOOT_WINDOW_UNITS)')
    for n in $window_units; do
        build_asm_mod "w$n" "$here/../common/desc_term.S" "-DQ9_TERM_NAME=\"w$n\" -DQ9_TERM_PORT=0xb8000 -DQ9_TERM_DRIVER=\"scpc\" -DQ9_TERM_UNIT=$((n-1))"
    done
    build_asm_mod snd "$here/../common/desc_snd.S" '-DQ9_SOUND_DRIVER="sndhda"'
    sound_module() {
        CC="$cc" LD="$ld" Q9X_PIC_ENTRY="$repo/$3.S" \
            sh "$here/build_module.sh" "$repo/$1" "$2" "$outdir/$2" "$modfix" \
            -I"$repo/kernel/native" -I"$kernel/port" -I"$repo/driver/sound/pc_x86" -Os
    }
    sound_module manager/sound/service sndfm manager/sound/service/entry
    sound_module manager/sound sndmix manager/sound/service/sndmix
    sound_module driver/sound/hda sndhda tools/image/x86/direct_driver
    build_asm_mod t0 "$here/../common/desc_term.S" '-DQ9_TERM_NAME="t0"'
    CC="$cc" LD="$ld" Q9X_PIC_ENTRY="$here/winman.S" sh "$here/build_module.sh" \
        "$repo/driver/video/winman" winman "$outdir/winman" "$modfix"
    CC="$cc" LD="$ld" Q9X_PIC_ENTRY="$here/direct_driver.S" \
        Q9X_EXTRA_SOURCES="driver/usb/xhci/xhci.c driver/usb/host/bus.c driver/input/hid.c driver/usb/pc_x86/uhci.c driver/bluetooth/usb_hci.c driver/bluetooth/usb_host.c driver/bluetooth/usb_register.c kernel/core/q9k_string.c" \
        sh "$here/build_module.sh" "$repo/driver/usb/pc_x86" usbpc "$outdir/usbpc" "$modfix"
    CC="$cc" LD="$ld" sh "$repo/driver/scf/pc_x86/build.sh" "$outdir/scpc" "$modfix"
else
    build_asm_mod term "$here/../common/desc_term.S"
fi
build_asm_mod w "$here/../common/desc_term.S" '-DQ9_TERM_SELECTOR -DQ9_TERM_PORT=0xb8000 -DQ9_TERM_DRIVER="scpc"'
build_asm_mod null "$here/../common/desc_n0.S"
build_asm_mod pipe "$here/../common/desc_pipe.S"
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    CC="$cc" LD="$ld" OUT="$outdir/ram" sh "$here/build_block.sh" rbram
    CC="$cc" LD="$ld" OUT="$outdir/ahci" sh "$here/build_block.sh" rbahci
    for n in 0 1 2 3 4 5; do
        build_asm_mod "hd$n" "$here/../common/desc_dd.S" "-DQ9_DD_NAME=\"hd$n\" -DQ9_DD_UNIT=$n -DQ9_DD_PORT=$((n+1)) -DQ9_DD_DRIVER=\"rbahci\" -DQ9_DD_MODE=1"
    done
    CC="$cc" LD="$ld" sh "$repo/manager/fatfm/service/build.sh" "$outdir/fatfm" "$modfix"
    build_asm_mod r0 "$here/../common/desc_dd.S" '-DQ9_DD_NAME=Q9_RECOVERY_NAME -DQ9_DD_PORT=0x210000 -DQ9_DD_UNIT=0 -DQ9_DD_DRIVER="rbram" -DQ9_DD_MODE=0x87'
    build_asm_mod h0 "$here/../common/desc_dd.S" '-DQ9_DD_NAME=Q9_SATA_NAME -DQ9_DD_FM="fatfm" -DQ9_DD_PORT=1 -DQ9_DD_UNIT=32 -DQ9_DD_DRIVER="rbahci" -DQ9_DD_MODE=0x87'
    cp "$outdir/ram/rbram" "$outdir/cfg/rbram"
else
    build_asm_mod h0 "$here/../common/desc_dd.S" '-DQ9_DD_NAME=Q9_SATA_NAME'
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

append_mod "$outdir/cfg/platform"    "kernel/ports/x86/platform.S"
append_mod "$outdir/rtcpc/rtcpc"    "driver/rtc/pc_x86"
append_mod "$outdir/cfg/init"        "tools/image/common/init.S"
append_mod "$outdir/ioman/ioman"     "ioman/paramblock"
append_mod "$outdir/scf/scf"         "manager/scf/scf_common"
append_mod "$outdir/sc16550/sc16550" "driver/scf/sc16550"
append_mod "$outdir/nuldrv/nuldrv"       "driver/scf/null"
append_mod "$outdir/pipe/pipeman"    "manager/pipe/pipe_common"
append_mod "$outdir/rbf32/rbf32"     "manager/rbf/rbf_common"
if [ "${Q9X_USB_BOOT:-0}" = 1 ]; then
    append_mod "$outdir/winman/winman" "driver/video/winman"
    append_mod "$outdir/sndfm/sndfm" "manager/sound/service"
    append_mod "$outdir/sndmix/sndmix" "manager/sound"
    append_mod "$outdir/sndhda/sndhda" "driver/sound/hda"
    append_mod "$outdir/cfg/snd" "tools/image/common/desc_snd.S"
    append_mod "$outdir/usbpc/usbpc" "driver/usb/pc_x86"
    append_mod "$outdir/scpc/scpc" "driver/scf/pc_x86"
    for n in $window_units; do
        append_mod "$outdir/cfg/w$n" "tools/image/common/desc_term.S"
    done
    append_mod "$outdir/cfg/t0" "tools/image/common/desc_term.S"
    append_mod "$outdir/fatfm/fatfm" "manager/fatfm"
    append_mod "$outdir/cfg/r0" "tools/image/common/desc_dd.S"
    append_mod "$outdir/cfg/h0" "tools/image/common/desc_dd.S"
    append_mod "$outdir/ahci/rbahci" "driver/block/ahci"
    for n in 0 1 2 3 4 5; do
        append_mod "$outdir/cfg/hd$n" "tools/image/common/desc_dd.S"
    done
    append_mod "$outdir/cfg/rbram" "driver/block/mapped"
else
    append_mod "$outdir/rbata/rbata" "driver/block/ata"
fi
append_mod "$outdir/cfg/term"        "tools/image/common/desc_term.S"
append_mod "$outdir/cfg/w"           "tools/image/common/desc_term.S"
append_mod "$outdir/cfg/null"          "tools/image/common/desc_n0.S"
append_mod "$outdir/cfg/pipe"        "tools/image/common/desc_pipe.S"
if [ "${Q9X_USB_BOOT:-0}" != 1 ]; then
    append_mod "$outdir/cfg/h0" "tools/image/common/desc_dd.S"
fi
if [ "${Q9X_ETHERNET:-0}" = 1 ]; then
    [ "${Q9X_USB_BOOT:-0}" = 1 ] || exit 2
    CC="$cc" LD="$ld" sh "$here/build_network.sh" "$outdir"
    build_asm_mod sock "$here/../common/desc_sock.S"
    append_mod "$outdir/sockman/sockman" "manager/network/paramblock"
    append_mod "$outdir/cfg/sock" "tools/image/common"
    append_mod "$outdir/e1000/e1000" "driver/network/e1000"
    append_mod "$outdir/netip/netip" "manager/network/common"
fi
if [ "${Q9X_SSH:-0}" = 1 ]; then
    [ "${Q9X_ETHERNET:-0}" = 1 ] || exit 2
    CC="$cc" LD="$ld" sh "$here/build_terminal.sh" "$outdir"
    append_mod "$outdir/pkman/pkman" "manager/pkman/paramblock"
    append_mod "$outdir/pkdvr/pkdvr" "driver/scf/pkdvr"
    for unit in 0 1; do
        for kind in pty tty; do
            master=""
            if [ "$kind" = pty ]; then master=-DQ9_PTY_MASTER; fi
            build_asm_mod "$kind$unit" "$here/../common/desc_pty.S" "-DQ9_PTY_NAME=\"$kind$unit\" -DQ9_PTY_UNIT=$unit $master"
            append_mod "$outdir/cfg/$kind$unit" "tools/image/common"
        done
    done
    build_asm_mod rng "$here/../common/desc_term.S" '-DQ9_TERM_PORT=0 -DQ9_TERM_NAME="rng" -DQ9_TERM_DRIVER="pcrng"'
    append_mod "$outdir/pcrng/pcrng" "driver/scf/pcrng"
    append_mod "$outdir/cfg/rng" "tools/image/common"
    CC="$cc" LD="$ld" python3 "$here/build_ssh.py" "$outdir" "${Q9_WOLFSSL:?}" "${Q9_WOLFSSH:?}"
fi
append_mod "$outdir/cmds/sysgo"      "cmds/sysgo/sysgo.c"
PYTHONPATH="$repo/tools" python3 - "$manifest" "${Q9X_USB_BOOT:-0}" <<'PYBOOT'
from pathlib import Path
import sys
import os
from q9build.bom import check_boot, expand
names = [line.split()[0] for line in Path(sys.argv[1]).read_text().splitlines()]
check_boot('x86' if sys.argv[2] == '1' else 'x86-ide',
           ['rbf' if name == 'rbf32' else name for name in names],
           ethernet=(expand('x86','pc_net') if os.getenv('Q9X_ETHERNET')=='1' else []) +
                    (expand('x86','pc_ssh') if os.getenv('Q9X_SSH')=='1' else []))
PYBOOT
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
    args += ['--usb-layout', '--serial-shell', '--console-font', str(repo/'driver/video/winman/fonts/console.fnt')]
if os.getenv('Q9X_ETHERNET')=='1':
    sys.path.insert(0,str(repo/'tools'))
    from q9build.bom import expand
    names.extend(expand('x86','pc_clients'))
    if os.getenv('Q9X_SSH')=='1':
        names.extend(expand('x86','ssh'))
        args.append('--compact')
names.extend(line.split()[0] for line in (out/'cmds/recovery.list').read_text().splitlines())
for name in names:
    args += ['--cmd', str(out / 'cmds' / name) + ':' + name]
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

# Bind the live-media policy to both binaries that can select a SATA root.
if [ "${Q9X_USB_BOOT:-0}" = 1 ] && [ "${Q9X_RECOVERY_ONLY:-0}" = 1 ]; then
    python3 - "$outdir" <<'PY'
import hashlib, json, sys
from pathlib import Path
out = Path(sys.argv[1])
(out/'recovery-only.json').write_text(json.dumps({
    name: hashlib.sha256((out/name).read_bytes()).hexdigest()
    for name in ('q9boot', 'q9boot.elf')
}))
PY
fi
