#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         q9dbg_version_probe_test.sh
#
# Description:  Emulator regression of Q$Q9Dbg through the real trap path. The kernel test process
#               (development kernel, boot "test") calls sub function 0 (version/capabilities) and
#               writes 'V' on success or 'v' on failure, then a trace probe "VW<records>R<bytes>:<head>"
#               (trace on, 3 x Q$ID, trace off, read one record) and a payload probe
#               "P<bytes>:<10 longs>" (detail level 2, registers and name of a Q$PrsNam entry). The
#               end marker is Q9DBGEND.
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
# Usage: tools/q9dbg_version_probe_test.sh
# Environment (optional): FLUX, OS9, MWOS, REFBOOT, Q9_TEST_TIMEOUT
#--------------------------------------------------------------------------------------------------

set -e
KDIR=$(cd "$(dirname "$0")/.." && pwd)
FLUX=${FLUX:-/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
OS9=${OS9:-${MWOS_HOST#Z:}/tools/macos/bin/os9}
WORK=$(mktemp -d -t q9dbg_version_probe)
trap 'rm -rf "$WORK"' EXIT

[ -x "$FLUX/build/macos/q9.exe" ] || { echo "emulator missing: $FLUX/build/macos/q9.exe" >&2; exit 1; }
[ -f "$REFBOOT" ] || { echo "reference boot file missing: $REFBOOT" >&2; exit 1; }

# 1. Build the normal development kernel (the probe is part of its test sequence).
Q9M_KERNEL_VARIANT=development Q9M_BOOT=test "$KDIR/build.sh" "$WORK/kb" > "$WORK/build.log" 2>&1 || true
if grep -qE 'operand size|Errors: 0*[1-9]' "$WORK/build.log" || [ ! -f "$WORK/kb/q9kernel" ]; then
    echo "FAIL  kernel build failed"; tail -40 "$WORK/build.log"; exit 1
fi

# 2. Reference modules, taken linearly from the reference boot file.
python3 "$KDIR/tools/extract_refmods.py" "$REFBOOT" "$WORK"

# 3. Image: boot chain on a freshly formatted image.
V="$WORK"
cat "$WORK/kb/q9kernel" "$V/vendor_init.mod" "$WORK/kb/forkchild" "$V/vendor_ioman.mod" \
    "$V/vendor_rbf.mod" "$V/vendor_cfide.mod" "$V/vendor_dd.mod" "$V/vendor_c0.mod" \
    "$V/vendor_scf.mod" "$V/vendor_sc68681.mod" "$V/vendor_term.mod" > "$WORK/ref.boot"
"$OS9" format -q -k -nQ9TEST -bs512 -l32768 -c32 "$WORK/img.hda" >/dev/null
Q9M_BUILD_DIR="$WORK/kb" "$KDIR/tools/mkbootfile.sh" "$WORK/ref.boot" "$WORK/img.hda" >/dev/null

# 4. Run up to the end marker of the payload probe ('V' alone comes too early).
dump="$FLUX/local_images/q9dbg_dump.txt"
rm -f "$dump"
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-30}" \
    expect -f "$KDIR/tools/run_kernel_test.exp" "$FLUX" "$WORK/img.hda" 'Q9DBGEND' "$WORK/console.log" \
    > "$WORK/expect.out" 2>&1 ) || true

if [ -f "$dump" ] && ! grep -q 'Vektor=0 (Fmt' "$dump"; then
    echo "FAIL  exception raised:"; grep -m1 'Vektor=' "$dump"; exit 1
fi

python3 - "$WORK/console.log" <<'PY'
import re
import sys

data = open(sys.argv[1], 'rb').read()
# Only the part after the real boot start counts: the spawn echo before it holds the random
# work directory name, which may contain a 'V' or 'v' itself.
idx = data.find(b'bootfile was found.')
if idx < 0:
    print('FAIL  boot start marker ("bootfile was found.") not in the console output')
    sys.exit(1)
s = data[idx:].decode('latin1', errors='replace').replace('\r', '')
# Register check reports of the development kernel ("!R c=.. reg before after") interrupt the
# probe output; they are removed before the probe is parsed.
s = re.sub(r'!R c=[0-9A-F]+ \w+ [0-9A-F]{8} [0-9A-F]{8}\n?', '', s)
if 'v' in s and 'V' not in s:
    print('FAIL  Q$Q9Dbg sub function 0 reported a failure (marker v)')
    sys.exit(1)
if 'V' not in s:
    print('FAIL  marker V (Q$Q9Dbg success) not found after the boot start')
    sys.exit(1)
print('ok    Q$Q9Dbg sub function 0 (version/capabilities): marker V, buffer size > 0')
m = re.search(r'VW([0-9A-F]{8})R([0-9A-F]{8}):([0-9A-F]{24})', s)
if not m:
    print('FAIL  trace probe "VW...R...:..." not found')
    sys.exit(1)
cnt, nread, hdr = int(m.group(1), 16), int(m.group(2), 16), bytes.fromhex(m.group(3))
if cnt < 6:
    print('FAIL  trace: only %d records, expected >= 6 (3 x Q$ID entry + return)' % cnt)
    sys.exit(1)
print('ok    trace on, 3 x Q$ID, trace off: %d records written' % cnt)
if nread != 12:
    print('FAIL  ring buffer read returned %d instead of 12 bytes' % nread)
    sys.exit(1)
rtype, rlen, code = hdr[0], hdr[1], hdr[2]
pid = (hdr[4] << 8) | hdr[5]
if rtype != 1 or code != 0x0C:
    print('FAIL  first record: type %d code $%02X, expected entry (1) Q$ID ($0C)' % (rtype, code))
    sys.exit(1)
if pid == 0:
    print('FAIL  first record carries no process id')
    sys.exit(1)
print('ok    first record: entry Q$ID, length %d, PID %d, tick %d; Q$Q9Dbg itself not traced'
      % (rlen, pid, int.from_bytes(hdr[6:10], 'big')))
mp = re.search(r'P([0-9A-F]{8}):([0-9A-F]{80})', s)
if not mp:
    print('FAIL  payload probe "P...:..." not found')
    sys.exit(1)
nread, rec = int(mp.group(1), 16), bytes.fromhex(mp.group(2))
if nread < 38:
    print('FAIL  payload probe read only %d bytes (expected >= 38)' % nread)
    sys.exit(1)
rtype, rlen, code = rec[0], rec[1], rec[2]
if rtype != 1 or code != 0x10 or rlen != 38:
    print('FAIL  payload record: type %d code $%02X length %d, expected entry Q$PrsNam ($10) length 38' % (rtype, code, rlen))
    sys.exit(1)
a0, nlen = int.from_bytes(rec[24:28], 'big'), rec[32]
name = rec[33:33 + nlen]
if a0 == 0 or nlen != 5 or name != b'ioman':
    print('FAIL  payload: A0=$%08X name length %d name %r, expected "ioman"' % (a0, nlen, name))
    sys.exit(1)
print('ok    detail level 2: Q$PrsNam entry with A0=$%08X and name "%s" in the record' % (a0, name.decode()))
PY
echo "ALL TESTS OK (q9dbg_version_probe_test.sh)"
