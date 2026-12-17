#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         startup_shell_test.sh
#
# Description:  Emulator regression of the startup chain in the kernel test process (switch
#               Q9M_TestStartup): Q$ChgDir data/execution directory, Q$Load mshell, Q$Dup/Q$Close of
#               standard input, Q$Open /dd/startup, Q$Fork mshell (marker Q9SHELLK), Q$Wait (marker
#               Q9SHELLW). Between them mshell echoes the startup lines and starts the external
#               command "echo" without an error. Errors are reported with l/d/c/o/f + error code.
#               The kernel is built in a copy with the switch on (the source tree stays unchanged);
#               csl and cio are appended to the boot file, CMDS/mshell and SYS/startup go into the
#               image.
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
# Usage: tools/startup_shell_test.sh
# Environment (optional): FLUX, OS9, MWOS, REFBOOT, Q9_TEST_TIMEOUT, Q9_KEEP_TEST_WORK=1
#--------------------------------------------------------------------------------------------------

set -e
KDIR=$(cd "$(dirname "$0")/.." && pwd)
FLUX=${FLUX:-$(cd "$(dirname "$0")/../../.." && pwd)/../Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
MWOS_HOST="${MWOS_HOST#Z:}"
OS9=${OS9:-$MWOS_HOST/tools/macos/bin/os9}
CMDSDIR=${CMDSDIR:-$MWOS_HOST/OS9/68000/CMDS}
# Digits only in the directory name: the emulator prints the image path, and a random capital
# "W" in it once triggered the marker too early.
WORK="${TMPDIR:-/tmp}/q9_startup_shell_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
if [ "${Q9_KEEP_TEST_WORK:-0}" = 1 ]; then echo "KEEP_WORK=$WORK"; else trap 'rm -rf "$WORK"' EXIT; fi

[ -x "$FLUX/build/macos/q9.exe" ] || { echo "emulator missing: $FLUX/build/macos/q9.exe" >&2; exit 1; }
[ -f "$REFBOOT" ] || { echo "reference boot file missing: $REFBOOT" >&2; exit 1; }
[ -f "$CMDSDIR/echo" ] || { echo "echo module missing: $CMDSDIR/echo" >&2; exit 1; }

# 1. Build the kernel with Q9M_TestStartup=1 (copy).
cp -R "$KDIR" "$WORK/src"
cp -R "$KDIR/../core" "$WORK/core"      # build.sh reads ../core/boot_memory.h
rm -rf "$WORK/src/build"
ENTRY="$WORK/src/q9m68k_entry.a"
sed -i.bak 's/^Q9M_TestStartup equ 0/Q9M_TestStartup equ 1/' "$ENTRY"
grep -q '^Q9M_TestStartup equ 1' "$ENTRY" || { echo "switch Q9M_TestStartup not found" >&2; exit 1; }
( cd "$WORK/src" && ./build.sh "$WORK/kb" ) > "$WORK/build.log" 2>&1 || true
if grep -qE 'operand size|Errors: 0*[1-9]' "$WORK/build.log" || [ ! -f "$WORK/kb/q9kernel" ]; then
    echo "FAIL  kernel build failed"; exit 1
fi

# 2. Reference modules, taken linearly from the reference boot file.
python3 "$KDIR/tools/extract_refmods.py" "$REFBOOT" "$WORK"

# 3. Image: boot chain first, then directories and files.
V="$WORK"
cat "$WORK/kb/q9kernel" "$V/vendor_init.mod" "$WORK/kb/forkchild" "$V/vendor_ioman.mod" \
    "$V/vendor_rbf.mod" "$V/vendor_cfide.mod" "$V/vendor_dd.mod" "$V/vendor_c0.mod" \
    "$V/vendor_scf.mod" "$V/vendor_sc68681.mod" "$V/vendor_term.mod" \
    "$V/vendor_csl.mod" "$V/vendor_cio.mod" > "$WORK/ref.boot"
"$OS9" format -q -k -nQ9TEST -bs512 -l32768 -c32 "$WORK/img.hda" >/dev/null
Q9M_BUILD_DIR="$WORK/kb" "$KDIR/tools/mkbootfile.sh" "$WORK/ref.boot" "$WORK/img.hda" >/dev/null
"$OS9" makdir "$WORK/img.hda,CMDS"
"$OS9" makdir "$WORK/img.hda,SYS"
"$OS9" copy "$V/vendor_mshell.mod" "$WORK/img.hda,CMDS/mshell" >/dev/null
"$OS9" attr -q -e -pe "$WORK/img.hda,CMDS/mshell" >/dev/null 2>&1 || true
"$OS9" copy "$WORK/kb/trace" "$WORK/img.hda,CMDS/trace" >/dev/null
"$OS9" attr -q -e -pe "$WORK/img.hda,CMDS/trace" >/dev/null 2>&1 || true
# An external command that mshell must load from the execution directory and fork.
"$OS9" copy "$CMDSDIR/echo" "$WORK/img.hda,CMDS/echo" >/dev/null
"$OS9" attr -q -e -pe "$WORK/img.hda,CMDS/echo" >/dev/null 2>&1 || true
printf '* Q9 startup test\rchd /dd\recho q9\rtrace show\r' > "$WORK/startup"
"$OS9" copy "$WORK/startup" "$WORK/img.hda,SYS/startup" >/dev/null

# 4. Wait for the unique end marker (a single W is not unique: the trace probe writes VW
#    before the startup branch is reached).
dump="$FLUX/local_images/q9dbg_dump.txt"
rm -f "$dump"
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-60}" \
    expect -f "$KDIR/tools/run_kernel_test.exp" "$FLUX" "$WORK/img.hda" 'Q9SHELLDONE' "$WORK/console.log" \
    > "$WORK/expect.out" 2>&1 ) || true

[ -f "$dump" ] || { echo "FAIL  no debug dump written"; exit 1; }
if ! grep -q 'Vektor=0 (Fmt' "$dump"; then
    echo "FAIL  exception raised:"; grep -m1 'Vektor=' "$dump"; exit 1
fi
python3 - "$WORK/console.log" <<'PY'
import re
import sys

s = open(sys.argv[1], 'rb').read().decode('latin1').replace('\r', '').replace('\n', '')
# Memory trace lines of Q$SRqMem/Q$SRtMem interrupt the output.
s = re.sub(r'\][FQ]\$S[A-Za-z]+ [^]]*?C=[0-9]( D0-L=0x[0-9A-F]+ A2-P=0x[0-9A-F]+)?', '', s)
start = s.find('Q9STARTUP')
if start < 0:
    print('FAIL  marker Q9STARTUP (startup branch) not reached')
    sys.exit(1)
k = s.find('Q9SHELLK', start)
w = s.find('Q9SHELLW', k) if k >= 0 else -1
end = s.find('Q9SHELLDONE', w) if w >= 0 else -1
if k < 0 or w < 0 or end < 0:
    what = {'l': 'Q$Load', 'd': 'Q$Dup', 'c': 'Q$Close', 'o': 'Q$Open', 'f': 'Q$Fork'}
    m = re.search(r'([ldcof])([0-9A-F]{8})', s[start:])
    print('FAIL  %s failed, D1=%s' % (what[m.group(1)], m.group(2)) if m else 'FAIL  Q9SHELLK/Q9SHELLW/Q9SHELLDONE not reached')
    sys.exit(1)
# Terminal output can arrive before the K marker (buffered output), so the content check takes
# the whole startup run up to W; K and W show separately that the fork ran.
body = s[start:w]
for line in ('* Q9 startup test', 'chd /dd'):
    if line not in body:
        print('FAIL  mshell did not echo the startup line "%s" (stdin/parameters?)' % line)
        sys.exit(1)
if 'syntax error' in body:
    print('FAIL  mshell reports "syntax error"')
    sys.exit(1)
for bad in ("can't execute", 'Error #'):
    if bad in body:
        print('FAIL  mshell reports at the external command: %s' % bad)
        sys.exit(1)
print('ok    mshell loaded, stdin redirected, startup file processed, ended; no exception')
PY
echo "ALL TESTS OK (startup_shell_test.sh)"
