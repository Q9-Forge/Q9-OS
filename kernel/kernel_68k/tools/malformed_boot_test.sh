#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         malformed_boot_test.sh
#
# Description:  Negative emulator regression of the boot module check in
#               Q9M_ModDirPopulateFromBootList (Q9M_CheckSyncWord/Q9M_ValidModuleHeader,
#               q9m68k_moddir.c). Builds two deliberately broken images (sync word broken in "rbf",
#               header parity broken in "cfide"; both in the part of the chain that mkbootfile.sh
#               copies unchanged) and checks with the debug dump that exactly the broken module is
#               missing from the module directory, that the modules behind it are still found,
#               and that no exception occurs.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/malformed_boot_test.sh
# Environment (optional): FLUX, OS9, MWOS, REFBOOT, Q9_TEST_TIMEOUT
#--------------------------------------------------------------------------------------------------

set -e
KDIR=$(cd "$(dirname "$0")/.." && pwd)
FLUX=${FLUX:-/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
OS9=${OS9:-${MWOS_HOST#Z:}/tools/macos/bin/os9}
WORK=$(mktemp -d -t malformed_boot)
trap 'rm -rf "$WORK"' EXIT

[ -x "$FLUX/build/macos/q9.exe" ] || { echo "emulator missing: $FLUX/build/macos/q9.exe" >&2; exit 1; }
[ -f "$REFBOOT" ] || { echo "reference boot file missing: $REFBOOT" >&2; exit 1; }

"$KDIR/build.sh" "$WORK/kb" > "$WORK/build.log" 2>&1 || true
if grep -qE 'operand size|Errors: 0*[1-9]' "$WORK/build.log" || [ ! -f "$WORK/kb/q9kernel" ]; then
    echo "FAIL  kernel build failed"; exit 1
fi
python3 "$KDIR/tools/extract_refmods.py" "$REFBOOT" "$WORK"

fail=0

# run_case <name> <module index> <sync|checksum> <module expected to be absent>
run_case() {
    name="$1"; corrupt_idx="$2"; corrupt_mode="$3"; expect_absent="$4"
    ref="$WORK/$name.boot"
    img="$WORK/$name.hda"
    dump="$FLUX/local_images/q9dbg_dump.txt"

    python3 - "$ref" "$corrupt_idx" "$corrupt_mode" "$WORK/kb" "$WORK" <<'PY'
import sys

ref, idx, mode, build, vendor = sys.argv[1:6]
idx = int(idx)
paths = [build + '/q9kernel', vendor + '/vendor_init.mod', build + '/forkchild',
         vendor + '/vendor_ioman.mod', vendor + '/vendor_rbf.mod', vendor + '/vendor_cfide.mod',
         vendor + '/vendor_dd.mod', vendor + '/vendor_c0.mod', vendor + '/vendor_scf.mod',
         vendor + '/vendor_sc68681.mod', vendor + '/vendor_term.mod']
parts = [bytearray(open(p, 'rb').read()) for p in paths]
assert parts[idx][:2] == b'\x4a\xfc'
if mode == 'sync':
    parts[idx][0] = 0x00
elif mode == 'checksum':
    parts[idx][0x10] ^= 0xFF
else:
    raise SystemExit('unknown mode ' + mode)
open(ref, 'wb').write(b''.join(parts))
PY

    "$OS9" format -q -k -nQ9TEST -bs512 -l32768 -c32 "$img" >/dev/null
    Q9M_BUILD_DIR="$WORK/kb" "$KDIR/tools/mkbootfile.sh" "$ref" "$img" >/dev/null

    rm -f "$dump"
    ( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-15}" \
        expect -f "$KDIR/tools/run_kernel_test.exp" "$FLUX" "$img" 'XXXNOMATCH' "$WORK/$name.log" \
        >"$WORK/$name.out" 2>&1 ) || true

    if [ ! -f "$dump" ]; then
        echo "FAIL  $name: no debug dump written"; fail=1; return
    fi
    # Only the exception line counts ("Vektor=<n> (Fmt"); the interrupt table lines of the dump
    # also contain "Vektor=".
    if grep -qE 'Vektor=[1-9][0-9]* \(Fmt' "$dump" 2>/dev/null; then
        echo "FAIL  $name: exception raised (expected: skipped cleanly)"; grep -E 'Vektor=[0-9]+ \(Fmt' "$dump" | head -1; fail=1; return
    fi
    if grep -q " Name=\"$expect_absent\"" "$dump"; then
        echo "FAIL  $name: broken module '$expect_absent' found in the module directory anyway"; fail=1; return
    fi
    # A module later in the chain must still be there: the scan went on after the broken entry.
    if ! grep -q 'Name="term"' "$dump"; then
        echo "FAIL  $name: following module 'term' missing, scan disturbed after the broken entry"; fail=1; return
    fi
    echo "ok    $name: '$expect_absent' skipped cleanly, scan went on up to 'term', no exception"
}

run_case syncword 4 sync rbf
# Short pause: two emulator runs right after each other need some time, else the second run can
# take over the dump of the first.
sleep 2
run_case checksum 5 checksum cfide

if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS OK (malformed_boot_test.sh)"
    exit 0
fi
echo "FAILED (malformed_boot_test.sh)"
exit 1
