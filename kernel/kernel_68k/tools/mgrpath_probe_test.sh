#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         mgrpath_probe_test.sh
#
# Description:  Emulator regression of the I/O manager path (Q$Open/Q$Read/Q$Close through the trap
#               dispatcher). In the standard boot nobody calls Q$Read/Q$Close by trap after the
#               manager registered, so errors in this path stay hidden. The script builds the
#               kernel with the probe Q9M_TestMgrPathProbe=1 (in a copy), puts a startup file with
#               known content into the image and checks the probe output: Q$Open("/dd/startup")
#               returns a local path N >= 3, path[N] is marked as manager path (bit 15),
#               Q$Read(N,16) returns 16 bytes "ABCDEFGH...", Q$Close(N) frees path[N], and no
#               exception (vector 0).
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-12-17| 0.11| Copy ../core beside the kernel copy (build.sh takes boot_memory.h there) | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/mgrpath_probe_test.sh
# Environment (optional): FLUX, OS9, MWOS, REFBOOT, Q9_TEST_TIMEOUT
#--------------------------------------------------------------------------------------------------

set -e
KDIR=$(cd "$(dirname "$0")/.." && pwd)
FLUX=${FLUX:-$(cd "$(dirname "$0")/../../.." && pwd)/../Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
OS9=${OS9:-${MWOS_HOST#Z:}/tools/macos/bin/os9}
WORK=$(mktemp -d -t mgrpath_probe)
trap 'rm -rf "$WORK"' EXIT

[ -x "$FLUX/build/macos/q9.exe" ] || { echo "emulator missing: $FLUX/build/macos/q9.exe" >&2; exit 1; }
[ -f "$REFBOOT" ] || { echo "reference boot file missing: $REFBOOT" >&2; exit 1; }

# 1. Build the kernel with the probe on (copy).
cp -R "$KDIR" "$WORK/src"
cp -R "$KDIR/../core" "$WORK/core"      # build.sh reads ../core/boot_memory.h
rm -rf "$WORK/src/build"
ENTRY="$WORK/src/q9m68k_entry.a"
sed -i.bak 's/^Q9M_TestMgrPathProbe equ 0/Q9M_TestMgrPathProbe equ 1/' "$ENTRY"
grep -q '^Q9M_TestMgrPathProbe equ 1' "$ENTRY" || { echo "switch Q9M_TestMgrPathProbe not found" >&2; exit 1; }
( cd "$WORK/src" && ./build.sh "$WORK/kb" ) > "$WORK/build.log" 2>&1 || true
if grep -qE 'operand size|Errors: 0*[1-9]' "$WORK/build.log" || [ ! -f "$WORK/kb/q9kernel" ]; then
    echo "FAIL  kernel build with probe failed"; exit 1
fi

# 2. Reference modules, taken linearly from the reference boot file.
python3 "$KDIR/tools/extract_refmods.py" "$REFBOOT" "$WORK"

# 3. Image: boot chain on a freshly formatted image, then the startup file.
V="$WORK"
cat "$WORK/kb/q9kernel" "$V/vendor_init.mod" "$WORK/kb/forkchild" "$V/vendor_ioman.mod" \
    "$V/vendor_rbf.mod" "$V/vendor_cfide.mod" "$V/vendor_dd.mod" "$V/vendor_c0.mod" \
    "$V/vendor_scf.mod" "$V/vendor_sc68681.mod" "$V/vendor_term.mod" > "$WORK/ref.boot"
"$OS9" format -q -k -nQ9TEST -bs512 -l32768 -c32 "$WORK/img.hda" >/dev/null
Q9M_BUILD_DIR="$WORK/kb" "$KDIR/tools/mkbootfile.sh" "$WORK/ref.boot" "$WORK/img.hda" >/dev/null
printf 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789\r' > "$WORK/startup"
"$OS9" copy "$WORK/startup" "$WORK/img.hda,startup" >/dev/null

# 4. Run until the test sequence behind the probe is reached.
dump="$FLUX/local_images/q9dbg_dump.txt"
rm -f "$dump"
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-40}" \
    expect -f "$KDIR/tools/run_kernel_test.exp" "$FLUX" "$WORK/img.hda" 'Hello from Q9-OS' "$WORK/console.log" \
    > "$WORK/expect.out" 2>&1 ) || true

[ -f "$dump" ] || { echo "FAIL  no debug dump written"; exit 1; }
if ! grep -q 'Vektor=0 (Fmt' "$dump"; then
    echo "FAIL  exception raised:"; grep -m1 'Vektor=' "$dump"; exit 1
fi

# 5. Check the probe output.
python3 - "$WORK/console.log" <<'PY'
import re
import sys

s = open(sys.argv[1], 'rb').read().decode('latin1').replace('\r', '').replace('\n', '')
# Memory trace lines of Q$SRqMem/Q$SRtMem interrupt the probe output.
s = re.sub(r'\][FQ]\$S[A-Za-z]+ [^]]*?C=[0-9]( D0-L=0x[0-9A-F]+ A2-P=0x[0-9A-F]+)?', '', s)
H = '([0-9A-F]{8})'
m = re.search('O%' + H + '&' + H * 6 + '#' + H + H + '"' + H + H + '&' + H * 6 + '!' + H + H + '&' + H * 6, s)
if not m:
    print('FAIL  probe output not found')
    sys.exit(1)
v = [int(x, 16) for x in m.groups()]
path = v[0] & 0xffff
pre, rd_c, rd_n, buf0, buf1 = v[1:7], v[7], v[8], v[9], v[10]
mid, cl_c, post = v[11:17], v[17], v[19:25]
fails = []
if not 3 <= path <= 5:
    fails.append('Q$Open returned path %d (expected local number 3..5)' % path)
elif not pre[path] & 0x8000:
    fails.append('path[%d]=%04x not marked as manager path' % (path, pre[path]))
if rd_c:
    fails.append('Q$Read carry set, D1=%#x' % rd_n)
elif rd_n != 16:
    fails.append('Q$Read returned %d instead of 16 bytes' % rd_n)
if (buf0, buf1) != (0x41424344, 0x45464748):
    fails.append('buffer %08x%08x instead of "ABCDEFGH"' % (buf0, buf1))
if 3 <= path <= 5 and not mid[path] & 0x8000:
    fails.append('path[%d] not marked again after Q$Read' % path)
if cl_c:
    fails.append('Q$Close carry set')
if 3 <= path <= 5 and post[path] != 0:
    fails.append('path[%d]=%04x not free after Q$Close' % (path, post[path]))
for f in fails:
    print('FAIL  ' + f)
if fails:
    sys.exit(1)
print('ok    manager path %d: open marks it, read 16 bytes "ABCDEFGH", close frees it, no exception' % path)
PY
echo "ALL TESTS OK (mgrpath_probe_test.sh)"
