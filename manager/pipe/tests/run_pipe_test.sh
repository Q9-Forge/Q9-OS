#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         run_pipe_test.sh
#
# Description:  Emulator test of the pipe file manager: builds pipeman and the 68k kernel, puts
#               pipeman into the boot file in place of the reference module of the same name,
#               boots, logs on and runs shell pipelines (short and long transfers, three stages).
#               The emulator runs with a throw-away image; master images are never touched.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tests/run_pipe_test.sh [atomic|development]   (default: development)
# Environment: Q9SDK (required), FLUX, REFBOOT, MWOS, OS9, Q9_TEST_TIMEOUT, Q9_KEEP_TEST_WORK=1,
#   Q9_PIPE_REFERENCE=1 (keep the reference module, to compare)
# Output: "ok"/"FAIL" per check; exit 0 only if everything passed.
#--------------------------------------------------------------------------------------------------

set -u
VARIANT=${1:-development}
HERE=$(cd "$(dirname "$0")" && pwd)
PDIR=$(cd "$HERE/.." && pwd)
KDIR=$(cd "$PDIR/../../kernel/kernel_68k" && pwd)
FLUX=${FLUX:-/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK/SRC/SYSTEM/Q9-Flux/Q9-Flux-68k}
REFBOOT=${REFBOOT:-$FLUX/../.hide/OS9Boot.noprot.test}
MWOS_HOST="${MWOS:-/Volumes/SSD1TB/projects/MWOS}"
OS9=${OS9:-$MWOS_HOST/tools/macos/bin/os9}
CMDSDIR=${CMDSDIR:-$MWOS_HOST/OS9/68000/CMDS}
CMDS="echo dir date setime grep count dump list"

die() { echo "FAIL  $*"; exit 1; }
[ -n "${Q9SDK:-}" ] || die "Q9SDK not set"
[ -x "$FLUX/build/macos/q9.exe" ] || die "emulator missing: $FLUX/build/macos/q9.exe"
[ -f "$REFBOOT" ] || die "reference boot file missing: $REFBOOT"
[ -x "$OS9" ] || die "image tool missing: $OS9"
for c in $CMDS; do [ -f "$CMDSDIR/$c" ] || die "command missing: $CMDSDIR/$c"; done
command -v expect >/dev/null 2>&1 || die "expect missing"

WORK="${TMPDIR:-/tmp}/q9_pipe_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
if [ "${Q9_KEEP_TEST_WORK:-0}" = 1 ]; then
    echo "KEEP_WORK=$WORK"
else
    trap 'rm -rf "$WORK"' EXIT
fi

# 1. Build pipeman and the kernel (real start: Q9M_BOOT=sysgo).
OUT="$WORK/pipe" sh "$PDIR/build.sh" > "$WORK/pipe.log" 2>&1 \n    || { tail -5 "$WORK/pipe.log"; die "pipeman build"; }
Q9M_KERNEL_VARIANT=$VARIANT Q9M_BOOT=sysgo "$KDIR/build.sh" "$WORK/kb" > "$WORK/build.log" 2>&1
[ -f "$WORK/kb/q9kernel" ] || { tail -8 "$WORK/build.log"; die "kernel build"; }

# 2. Image: reference boot file with our kernel and our pipeman, then the file system.
IMG="$WORK/img.hda"
"$OS9" format -q -k -nQ9PIPE -bs512 -l32768 -c32 "$IMG" > "$WORK/format.log" 2>&1 || die "format"
repl="$WORK/pipe/pipeman"
[ "${Q9_PIPE_REFERENCE:-0}" = 1 ] && repl=""
Q9_REPLACE_MODULES="$repl" Q9_BOOT_MODULES="$WORK/kb/os9p2" Q9M_BUILD_DIR="$WORK/kb" \
    "$KDIR/tools/mkbootfile.sh" --disk "$REFBOOT" "$IMG" > "$WORK/mkboot.log" 2>&1 \
    || { tail -5 "$WORK/mkboot.log"; die "mkbootfile.sh"; }
if [ -n "$repl" ]; then
    grep -q "replaced: pipeman" "$WORK/mkboot.log" || die "pipeman not replaced in the boot file"
fi
"$OS9" makdir "$IMG,CMDS" >/dev/null 2>&1 || die "makdir CMDS"
"$OS9" makdir "$IMG,SYS" >/dev/null 2>&1 || die "makdir SYS"
for c in $CMDS; do
    "$OS9" copy "$CMDSDIR/$c" "$IMG,CMDS/$c" >/dev/null 2>&1 || die "copy $c"
    "$OS9" attr -q -e -pe "$IMG,CMDS/$c" >/dev/null 2>&1 || true
done
printf '* Q9 pipe test startup\rchx /dd/CMDS\rchd /dd\rsetime 26/10/15 12:00:00\r' > "$WORK/startup"
printf 'q9test,,0.0,128,/dd/CMDS,/dd,mshell -l\r' > "$WORK/password"
printf 'Q9 pipe test image\r' > "$WORK/motd"
for f in startup password motd; do
    "$OS9" copy "$WORK/$f" "$IMG,SYS/$f" >/dev/null 2>&1 || die "copy SYS/$f"
done

# 3. Emulator run.
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-90}" \
    expect -f "$HERE/run_pipe_test.exp" "$FLUX" "$IMG" "$WORK/console.log" \n    > "$WORK/expect.out" 2>&1 )
erc=$?
if [ $erc -ne 0 ]; then
    grep -a "PIPE-TEST" "$WORK/expect.out" | head -3
    tr -d '\r' < "$WORK/console.log" | grep -av '^\s*$' | tail -8 | cut -c1-120 | sed 's/^/        /'
    die "boot/login/commands ($erc)"
fi

# 4. Check the output.
python3 - "$WORK/console.log" <<'PY'
import re, sys
raw = open(sys.argv[1], 'rb').read().decode('latin1').replace('\r', '')
NOISE = re.compile(r'^\s*(\][FQ]\$|M [APFLR] r=|\[q9dbg\]|\$ ?$)')

def block(n):
    """Lines of block n without trace lines, prompts and the echo of the typed line."""
    m = re.search(r'\nzq9b%d\n(.*?)\nzq9e%d' % (n, n), raw, re.S)
    if not m:
        return None
    return [l.strip() for l in m.group(1).split('\n')
            if not NOISE.match(l) and not l.lstrip().startswith('$ ')]

bad = []
def check(name, cond, detail=''):
    print(('ok    ' if cond else 'FAIL  ') + name + ('' if cond else ' -- ' + repr(detail)[:300]))
    if not cond:
        bad.append(name)

b = block(1); check('echo ! grep', b is not None and 'q9pipeok' in b, b)
b = block(2); check('dir ! grep echo', b is not None and any('echo' in l for l in b), b)
b = block(3); n = [int(x) for l in (b or []) for x in re.findall(r'\b(\d+)\b', l)]
check('dump ! count -l: long transfer',
      b is not None and n and max(n) > 50 and not any('rror' in l for l in b), b)
b = block(4)
check('three-stage pipeline', b is not None and any(re.search(r'\b1\b', l) for l in b) and not any('rror' in l for l in b), b)
sys.exit(1 if bad else 0)
PY
