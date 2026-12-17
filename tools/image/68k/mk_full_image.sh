#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         mk_full_image.sh
# Description:  Builds the full Q9 68k image for Q9-Flux (CB030 board): a boot ROM q9rom.bin and a
#               CompactFlash disk disk.img.
#               ROM: the start code of the given board ROM (everything before its first module) is
#               kept; the embedded modules are replaced by the Q9 ones: kernel (module name
#               "kernel", which the start code searches), init, os9p2, ioman, scf, rbf, pipeman,
#               sc68681, qata, null, the descriptors term, pipe, nil, dd, c0 and sysgo. A ROM
#               without modules (the own start code of Q9-Boot, make rom-cb030) gets them behind
#               its last byte, 16-byte aligned.
#               Boot file: the same module chain as /dd/OS9Boot, entered in LSN 0 (rbf --boot, like
#               os9gen -e); the Q9-Boot start code loads it from the CompactFlash and uses the ROM
#               modules only when the disk holds none (Q9_BOOT_FILE=0: no boot file).
#               Disk (classic RBF, 512- or 256-byte sectors, Q9-Tools rbf): the commands of cmds/,
#               every Q9-Tools command QCC builds for 68k, the native compiler (stages, qcc, qmake,
#               /dd/DEFS/Q9, /dd/LIBS/Q9, /dd/SYS/qcc.conf, empty /dd/CMDS_QCC) and the SYS data
#               (tools/image/q9tree.py).
#               Usage: tools/image/68k/mk_full_image.sh [output directory]
#               default output: $Q9SDK/DIST/68K/Q9FLUX (q9rom.bin, disk.img, DD/, DD.manifest)
#               Start:  q9.exe --rom <out>/q9rom.bin --cf <out>/disk.img
#               Check:  tools/image/68k/test_full_image.sh <out>
# Owner:        afoe
# Version:      0.14
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-12| 0.10| Initial version                                                          | afoe
# 26-12-13| 0.11| qata from driver/block/qata                                              | cla
# 26-12-17| 0.12| Board ROM may be start code only (Q9-Boot q9boot_cb030.bin)             | cla
# 26-12-17| 0.13| Kernel with QCC by default (Q9M_TOOLCHAIN=qcc); MWOS only for mw         | cla
# 26-12-17| 0.14| Boot file /dd/OS9Boot with the module chain, entered in LSN 0 (--boot)   | cla
#---------+-----+--------------------------------------------------------------------------+------
# Environment: Q9SDK (required), Q9_ROM_IMAGE (board ROM whose start code is kept, required: the
#              Microware ROM or Q9-Boot build/q9boot_cb030.bin),
#              Q9M_TOOLCHAIN (kernel tool chain: qcc, the default, or mw = reference compiler under
#              Wine, then MWOS is needed; see kernel_68k/README), Q9CMDS (QCC tools of the kernel
#              build, default the SDK),
#              Q9_TOOLS (default ../Q9-Tools), Q9_QCC (default ../Q9-QCC), Q9_DISK_SIZE (64M),
#              Q9_RBF (RBF image tool: rbf on PATH, else $Q9_TOOLS/DEVELOPMENT/rbf/rbf),
#              Q9_BOOT_FILE (1, the default: /dd/OS9Boot as boot file; 0: none),
#              Q9_SECTOR_SIZE (logical sector size of the disk, 512 or 256; qata reads 256 through
#              deblocking; the descriptors dd and c0 in the ROM get the same size)
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
[ -n "${Q9SDK:-}" ] || { echo "FAIL  Q9SDK not set"; exit 2; }
[ -f "${Q9_ROM_IMAGE:-}" ] || { echo "FAIL  Q9_ROM_IMAGE (board ROM) not set or missing"; exit 2; }
OUT=${1:-$Q9SDK/DIST/68K/Q9FLUX}
Q9_TOOLS=${Q9_TOOLS:-$ROOT/../Q9-Tools}
Q9_QCC=${Q9_QCC:-$ROOT/../Q9-QCC}
SIZE=${Q9_DISK_SIZE:-64M}
SECT=${Q9_SECTOR_SIZE:-512}
case "$SECT" in 256|512) ;; *) echo "FAIL  Q9_SECTOR_SIZE must be 256 or 512 (qata)"; exit 2;; esac
[ "$SECT" = 256 ] && echo "WARNING  256-byte sectors: the disk does not mount yet (qata deblocking / rbf, open)"
RBF=${Q9_RBF:-$(command -v rbf || echo "$Q9_TOOLS/DEVELOPMENT/rbf/rbf")}
[ -x "$RBF" ] || { echo "FAIL  RBF image tool not found: $RBF (Q9_RBF)"; exit 2; }
T=$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN
QLIB=$Q9SDK/Q9/68K/LIBS
QDEFS=$Q9SDK/Q9/68K/DEFS/QCC
W=$(mktemp -d "${TMPDIR:-/tmp}/q968kimg.XXXXXX")
trap 'rm -rf "$W"' EXIT
die() { echo "FAIL  $*"; exit 1; }
export PATH="$T:$PATH" Q9SDK

# --- 1. kernel and system modules -----------------------------------------------------------------
echo "kernel and system modules"
Q9M_TOOLCHAIN=${Q9M_TOOLCHAIN:-qcc} Q9M_KERNEL_VARIANT=${Q9M_KERNEL_VARIANT:-development} Q9M_BOOT=sysgo \
    Q9M_TRACEBOOT=0 bash "$ROOT/kernel/kernel_68k/build.sh" "$W/kb" > "$W/kernel.log" 2>&1 || { tail -5 "$W/kernel.log"; die "kernel"; }
( cd "$ROOT/ioman" && make clean > /dev/null && make module Q9_SDK="$Q9SDK" ) > "$W/ioman.log" 2>&1 \
    || { tail -3 "$W/ioman.log"; die "ioman"; }
cp "$ROOT/ioman/build/ioman" "$W/ioman"
for m in manager/scf:scf manager/rbf:rbf manager/pipe:pipeman driver/scf/sc68681:sc68681 \
         driver/scf/null:null driver/block/qata:qata; do
    OUT="$W/mod" sh "$ROOT/${m%%:*}/build.sh" >> "$W/mod.log" 2>&1 || { tail -3 "$W/mod.log"; die "${m%%:*}"; }
done
OUT="$W/cmds" sh "$ROOT/cmds/build.sh" > "$W/cmds.log" 2>&1 || { tail -3 "$W/cmds.log"; die "cmds"; }
MK="python3 $ROOT/tools/mkmod.py"
$MK init -o "$W/init" && $MK scf term sc68681 -o "$W/term" && $MK pipe pipe -o "$W/pipe" \
    && $MK scf nil null port=0 vector=0 irqlvl=0 eko=0 -o "$W/nil" || die "configuration modules"
for d in dd c0; do
    python3 "$ROOT/tools/mkdesc.py" $d qata port=0xFFFFE000 devcon=000100000000000000000000 ssize="$SECT" \
        -o "$W/$d" || die "$d"
done

# --- 2. ROM: start code of the board ROM + Q9 modules ---------------------------------------------
echo "ROM"
mkdir -p "$OUT"
python3 - "$Q9_ROM_IMAGE" "$OUT/q9rom.bin" "$ROOT/tools/mkmod.py" "$W" "$W/OS9Boot" <<'PY' || die "ROM"
import importlib.util, struct, sys
rom_in, rom_out, mkmod, w, boot_out = sys.argv[1:]
spec = importlib.util.spec_from_file_location('mkmod', mkmod); mk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mk)
rom = bytearray(open(rom_in, 'rb').read())
def is_module(d, i):
    if d[i:i + 2] != b'\x4a\xfc' or i + 0x30 > len(d):
        return False
    par = 0
    for k in range(0, 0x30, 2):
        par ^= struct.unpack('>H', d[i + k:i + k + 2])[0]
    return par == 0xffff
start = next((i for i in range(0, len(rom) - 0x30, 2) if is_module(rom, i)), None)
if start is None:       # start code only (Q9-Boot): it searches the module chain behind itself
    start = (len(rom.rstrip(b'\xff')) + 15) & ~15
kernel = bytearray(open(f'{w}/kb/q9kernel', 'rb').read())   # the start code searches "kernel"
name = struct.unpack('>I', kernel[0x0c:0x10])[0]
assert kernel[name:name + 9] == b'q9kernel\0'
kernel[name:name + 9] = b'kernel\0\0\0'
kernel[-3:] = struct.pack('>I', mk.q9_crc(kernel[:-3]))[1:]
mods = [bytes(kernel)] + [open(f'{w}/{m}', 'rb').read() for m in
        ('init', 'kb/os9p2', 'ioman', 'mod/scf', 'mod/rbf', 'mod/pipeman', 'mod/sc68681', 'mod/qata',
         'mod/null', 'term', 'pipe', 'nil', 'dd', 'c0', 'cmds/sysgo')]
blob = b''.join(mods)
if start + len(blob) > len(rom):
    raise SystemExit('modules do not fit into the ROM')
rom[start:] = b'\xff' * (len(rom) - start)
rom[start:start + len(blob)] = blob
open(rom_out, 'wb').write(rom)
open(boot_out, 'wb').write(blob)        # the same chain as boot file on the disk
print(f'  start code {start:#x} bytes kept, {len(mods)} modules ({len(blob)} bytes), {len(rom) - start - len(blob)} free')
PY

# --- 3. Q9-Tools (QCC, 68k) ----------------------------------------------------------------------
echo "Q9-Tools (QCC, 68k)"
mkdir -p "$W/tools"
for g in SYSTEM UNIX NETWORK MEDIA DEVELOPMENT; do        # qmake runs the groups, one tool at a time
    for d in "$Q9_TOOLS/$g"/*/; do
        [ -f "$d/q9makefile" ] || continue
        app=(); grep -q '^MODULE *=' "$d/q9makefile" && app=('-DAPP=$(MODULE)')   # without the Q prefix
        ( cd "$d" && qmake -P AQQ -DTARGET_OUTPUT_DIR="$W/tools" ${app[@]+"${app[@]}"} all ) >> "$W/tools.log" 2>&1
    done
done
for t in iso2kr kr2iso; do                                 # host tools, also built for the target
    src=$(sed -n 's/^SOURCE *= *//p' "$Q9_TOOLS/DEVELOPMENT/$t/q9makefile" | head -1)
    ( cd "$Q9_TOOLS/DEVELOPMENT/$t" && qcc -I"$QDEFS" -o "$W/tools/$t" "$src" ) >> "$W/tools.log" 2>&1
done
echo "  $(ls "$W/tools" | wc -l | tr -d ' ') commands"

# --- 4. native compiler --------------------------------------------------------------------------
echo "native compiler"
( cd "$Q9_QCC" && QCC_CONFIG="$Q9SDK/macOS/ARM64/SYS/qcc.conf" QCC_INCLUDE="$QDEFS" qmake -P ACA all-qcc ) \
    > "$W/stages.log" 2>&1 || { tail -3 "$W/stages.log"; die "compiler stages (all-qcc)"; }
mkdir -p "$W/compiler" && cp "$Q9SDK"/Q9/68K/CMDS_QCC/* "$W/compiler/"
( cd "$W" && qcc --largedata --stack 128K -I"$QDEFS" -o "$W/compiler/qcc" "$Q9_QCC/Q9-QCC/src/qcc_q9.c" \
    && qcc -c --largedata -I"$QDEFS" -I"$Q9_QCC/Q9-Make/src" -D_Q9OS -o "$W/mk_qmake.r" "$Q9_QCC/Q9-Make/src/qmake.c" \
    && qcpp -D_Q9OS -I"$QDEFS" -I"$Q9_QCC/Q9-Make/src" "$Q9_QCC/Q9-Make/src/platform_q9.c" "$W/pf.i" \
    && qcir @"$W/pf.i" > "$W/pf.ir" && qir68k "$W/pf.ir" "$W/pf.s68" -native -part -largedata -remotedata \
    && qo68k "$W/pf.s68" "$W/pf_o.s68" && qr68k "$W/pf_o.s68" "$W/pf.r" \
    && ql68k -a "$QLIB/q9_start.r" "$W/mk_qmake.r" "$W/pf.r" -l="$QLIB/qclib.l" -M=64K -O="$W/compiler/qmake" -n=qmake \
    ) > "$W/native.log" 2>&1 || { tail -3 "$W/native.log"; die "qcc/qmake for 68k"; }

# --- 5. /dd tree and disk -------------------------------------------------------------------------
echo "tree and disk"
mkdir -p "$W/cmds_img" "$W/tools_img" "$W/sys"
cp "$W"/cmds/{q9sh,tsmon,login,su,tmode,xmode,mkdatmod} "$W/cmds_img/"
for f in "$W"/tools/*; do [ -e "$W/cmds_img/$(basename "$f")" ] || cp "$f" "$W/tools_img/"; done
printf 'super,q9,0.0,128,.,/dd,q9sh\nguest,,1.1,128,.,/dd,q9sh\n' > "$W/sys/password"
printf '* Q9 68k image -- startup\n' > "$W/sys/startup"
python3 "$ROOT/tools/image/q9tree.py" --out "$OUT/DD" --cpu 68K --sdk "$Q9SDK" --cmds "$W/cmds_img" \
    --cmds "$W/tools_img" --cmds "$W/compiler" --put "$W/sys/password:SYS/password" \
    --put "$W/sys/startup:SYS/startup" --mkdir CMDS_QCC --errno "$ROOT/include/q9errno.h" \
    --man "$Q9_TOOLS" --text-cr || die "q9tree.py"
BOOTARG=(); BOOTNOTE=
if [ "${Q9_BOOT_FILE:-1}" = 1 ]; then
    cp "$W/OS9Boot" "$OUT/DD/OS9Boot" && BOOTARG=(--boot OS9Boot) && BOOTNOTE=" and boot file /dd/OS9Boot"
else
    rm -f "$OUT/DD/OS9Boot"
fi
rm -f "$OUT/disk.img"
"$RBF" create "$OUT/disk.img" --format os9-68k --sector-size "$SECT" --size "$SIZE" --label Q9-68K \
    --tree "$OUT/DD" ${BOOTARG[@]+"${BOOTARG[@]}"} > /dev/null || die "rbf create"
echo "done: $OUT (q9rom.bin, disk.img with $SECT-byte sectors$BOOTNOTE, DD/)"
