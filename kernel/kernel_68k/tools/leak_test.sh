#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         leak_test.sh
#
# Description:  Long run and resource balance: boots like login_shell_test.sh up to the login and
#               types lines with about CYCLES cycles (default echo/date/pd, 8 cycles per line,
#               i.e. many fork/exit cycles). The development kernel writes every allocation "M A"
#               and release "M F" to the console; a marker after WARMUP cycles (modules loaded,
#               buffers filled) and one at the end are compared: blocks additionally in use at the
#               end count as a leak. The lines "M R" give module link sum, directory entries and
#               used trap slots, which must not grow either. Test programs report their own errors.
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
# Usage: tools/leak_test.sh [CYCLES] [WARMUP]     (default 100 and 7; 333 cycles = about 1000 forks)
# Environment: as login_shell_test.sh, plus Q9_LEAK_TIMEOUT (seconds for the loop, default 900),
#   Q9M_LEAK_MAX_BYTES (allowed growth between the markers, default 0), Q9M_LEAK_MAX_LINKS
#   (default 0), Q9M_LEAK_CMDS and Q9M_LEAK_PER (see run_leak_test.exp)
# Exit 0 only if the growth is not larger.
#--------------------------------------------------------------------------------------------------

set -u
CYCLES=${1:-100}
WARMUP=${2:-7}
VARIANT=development

KDIR=$(cd "$(dirname "$0")/.." && pwd)
FLUX=${FLUX:-/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
MWOS_HOST="${MWOS_HOST#Z:}"
OS9=${OS9:-$MWOS_HOST/tools/macos/bin/os9}
CMDSDIR=${CMDSDIR:-$MWOS_HOST/OS9/68000/CMDS}

die() { echo "FAIL  $*"; exit 1; }
[ -x "$FLUX/build/macos/q9.exe" ] || die "emulator missing: $FLUX/build/macos/q9.exe"
[ -f "$REFBOOT" ] || die "reference boot file missing: $REFBOOT"
[ -x "$OS9" ] || die "os9 image tool missing: $OS9"
for c in echo date pd dir setime; do [ -f "$CMDSDIR/$c" ] || die "command missing: $CMDSDIR/$c"; done
command -v expect >/dev/null 2>&1 || die "expect missing"
[ "$WARMUP" -lt "$CYCLES" ] || die "WARMUP must be smaller than CYCLES"

WORK="${TMPDIR:-/tmp}/q9_leak_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
if [ "${Q9_KEEP_TEST_WORK:-0}" = 1 ]; then echo "KEEP_WORK=$WORK"; else trap 'rm -rf "$WORK"' EXIT; fi

Q9M_KERNEL_VARIANT=$VARIANT Q9M_BOOT=sysgo "$KDIR/build.sh" "$WORK/kb" > "$WORK/build.log" 2>&1
brc=$?
if [ $brc -ne 0 ] || [ ! -f "$WORK/kb/q9kernel" ] || grep -qE 'operand size|Errors: 0*[1-9]|^ERROR:|BUILD ABORTED' "$WORK/build.log"; then
    tail -12 "$WORK/build.log" | sed 's/^/        /'
    die "[$VARIANT] kernel build failed"
fi

IMG="$WORK/img.hda"
"$OS9" format -q -k -nQ9TEST -bs512 -l65536 -c32 "$IMG" > "$WORK/format.log" 2>&1 || die "os9 format"
Q9M_BUILD_DIR="$WORK/kb" "$KDIR/tools/mkbootfile.sh" "$REFBOOT" "$IMG" > "$WORK/mkboot.log" 2>&1 \
    || { tail -5 "$WORK/mkboot.log"; die "mkbootfile.sh"; }
"$OS9" makdir "$IMG,CMDS" >/dev/null 2>&1 || die "makdir CMDS"
"$OS9" makdir "$IMG,SYS" >/dev/null 2>&1 || die "makdir SYS"
for c in echo date pd dir setime; do
    "$OS9" copy "$CMDSDIR/$c" "$IMG,CMDS/$c" >/dev/null 2>&1 || die "copy $c"
    "$OS9" attr -q -e -pe "$IMG,CMDS/$c" >/dev/null 2>&1 || true
done
# Test programs from the kernel build (Q9M_LEAK_CMDS="tlinkerr;", "openleak;", ...).
for c in trapfail tlinkerr dbgchild dbgtest semchild semtest alarmtest openleak; do
    "$OS9" copy "$WORK/kb/$c" "$IMG,CMDS/$c" >/dev/null 2>&1 || die "copy $c"
    "$OS9" attr -q -e -pe "$IMG,CMDS/$c" >/dev/null 2>&1 || true
done
printf '* Q9 leak startup\rchx /dd/CMDS\rchd /dd\rsetime 26/10/15 12:00:00\r' > "$WORK/startup"
printf 'q9test,,0.0,128,/dd/CMDS,/dd,mshell -l\r' > "$WORK/password"
printf 'Q9 leak image\r' > "$WORK/motd"
for f in startup password motd; do
    "$OS9" copy "$WORK/$f" "$IMG,SYS/$f" >/dev/null 2>&1 || die "copy SYS/$f"
    "$OS9" attr -q -r -pr -w -pw "$IMG,SYS/$f" >/dev/null 2>&1 || true   # openleak opens motd for reading
done

export Q9M_LEAK_CYCLES="$CYCLES"

dump="$FLUX/local_images/q9dbg_dump.txt"
rm -f "$dump"
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-90}" \
    expect -f "$KDIR/tools/run_leak_test.exp" "$FLUX" "$IMG" "$WORK/console.log" > "$WORK/expect.out" 2>&1 )
erc=$?
if [ $erc -ne 0 ]; then
    grep -a "LEAK-TEST" "$WORK/expect.out" "$WORK/console.log" 2>/dev/null | head -3 | sed 's/^[^:]*://'
    echo "        last console lines:"; tr -d '\r' < "$WORK/console.log" | grep -av '^\s*$' | tail -8 | cut -c1-120 | sed 's/^/        /'
    die "boot/login/loop ($erc)"
fi

# openleak reports a failed open: a path the process end did not close keeps the file locked.
if grep -aq 'openleak: open failed' "$WORK/console.log"; then
    echo "FAIL  openleak: $(grep -ac 'openleak: open failed' "$WORK/console.log") failed opens (I/O manager path open after process end)"
    exit 1
fi
# tlinkerr reports the error code of every Q$TLink round: expected A5 (init error, twice) and CF (memory).
if grep -aE '^tlink (init|init again|mem) err=' "$WORK/console.log" | tr -d '\r' | grep -avE '^tlink (init|init again) err=A5$|^tlink mem err=CF$' | grep -aq .; then
    echo "FAIL  tlinkerr: unexpected error codes: $(grep -aE '^tlink (init|init again|mem) err=' "$WORK/console.log" | tr -d '\r' | grep -avE '^tlink (init|init again) err=A5$|^tlink mem err=CF$' | sort | uniq -c | tr '\n' ';')"
    exit 1
fi
if grep -aqE '(semtest|alarmtest|dbgtest) failed|tlinkerr load failed' "$WORK/console.log"; then
    echo "FAIL  $(grep -aE '(semtest|alarmtest|dbgtest) failed|tlinkerr load failed' "$WORK/console.log" | tr -d '\r' | sort | uniq -c | head -2 | tr '\n' ';')"
    exit 1
fi
python3 - "$WORK/console.log" "$CYCLES" "$WARMUP" "${Q9M_LEAK_MAX_BYTES:-0}" "${Q9M_LEAK_MAX_LINKS:-0}" <<'PY' || exit 1
import re
import sys

log, cycles, warm, maxbytes, maxlinks = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5])
raw = open(log, 'rb').read().decode('latin1').replace('\r', '')
EV = re.compile(r'^M ([APFLR]) r=([0-9A-F]+) a=([0-9A-F]+) s=([0-9A-F]+) e=([0-9A-F]+)', re.M)
# No start-of-line anchor: with interleaved output of several processes the marker can stand in
# the middle of a line. The terminal echo also ends like this, but the command output comes later.
MARK = re.compile(r'zq(mid1|end1)\s*$', re.M)
events = [(m.start(), m.group(1), int(m.group(3), 16), int(m.group(4), 16), int(m.group(5), 16)) for m in EV.finditer(raw)]
marks = {m.group(1): m.start() for m in MARK.finditer(raw)}
if 'mid1' not in marks or 'end1' not in marks:
    print("FAIL  markers missing in the log: %s" % sorted(marks))
    sys.exit(1)


def snapshot(pos):
    """Blocks in use before pos: e= is the error code for A/L, the neighbour address for F."""
    live = {}
    for p, op, addr, size, err in events:
        if p >= pos:
            break
        if op in 'AL':
            if err == 0:
                live[addr] = size
        elif op == 'F':
            live.pop(addr, None)
    return live


RES = re.compile(r'^M R r=([0-9A-F]+) a=([0-9A-F]+) s=([0-9A-F]+)', re.M)
resev = [(m.start(), int(m.group(1), 16), int(m.group(2), 16), int(m.group(3), 16)) for m in RES.finditer(raw)]


def lastres(pos):
    """Last "M R" line before pos: (link sum, directory entries, trap slots)."""
    last = None
    for p, links, ent, slots in resev:
        if p >= pos:
            break
        last = (links, ent, slots)
    return last


mid, end = snapshot(marks['mid1']), snapshot(marks['end1'])
r1, r2 = lastres(marks['mid1']), lastres(marks['end1'])
procs = sum(1 for p, op, *_ in events if op == 'P' and marks['mid1'] <= p < marks['end1'])
# The SUMS decide: a buffer created again at another address is no leak.
gbytes = sum(end.values()) - sum(mid.values())
print("cycles %d (marker after %d), process ends between the markers: %d" % (cycles, warm, procs))
print("in use at marker 1: %d blocks, %d bytes; at the end: %d blocks, %d bytes" % (len(mid), sum(mid.values()), len(end), sum(end.values())))
print("growth: %d blocks, %d bytes" % (len(end) - len(mid), gbytes))
extra = {}
for s in end.values():
    extra[s] = extra.get(s, 0) + 1
for s in mid.values():
    extra[s] = extra.get(s, 0) - 1
for s, n in sorted(extra.items()):
    if n:
        print("    size %d bytes: %+d blocks" % (s, n))
ok = gbytes <= maxbytes
print("%s  memory balance: growth %d bytes (allowed %d)" % ("ok  " if ok else "FAIL", gbytes, maxbytes))
if r1 and r2:
    print("module link sum: %d -> %d, module directory entries: %d -> %d, used trap slots: %d -> %d"
          % (r1[0], r2[0], r1[1], r2[1], r1[2], r2[2]))
    okr = (r2[0] - r1[0] <= maxlinks) and (r2[2] - r1[2] <= 0)
    print("%s  resource balance: links %+d (allowed %d), trap slots %+d (allowed 0)"
          % ("ok  " if okr else "FAIL", r2[0] - r1[0], maxlinks, r2[2] - r1[2]))
    ok = ok and okr
else:
    print("FAIL  no 'M R' lines in the log (resource balance not measurable)")
    ok = False
sys.exit(0 if ok else 1)
PY
