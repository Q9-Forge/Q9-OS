#!/bin/bash
#--------------------------------------------------------------------------------------------------
# File:         login_shell_test.sh
#
# Description:  Regression test of the REAL start: sysgo -> SYS/startup (mshell) -> tsmon -> login
#               -> mshell -> commands. Builds the kernel (variant atomic or development, each with
#               Q9M_BOOT=sysgo), assembles a fresh test image, boots it in the emulator, logs on as
#               "q9test" (no password) and checks the output of the commands and test programs.
#               The emulator dump must also report vector 0 (no exception). The emulator runs with
#               a throw-away image; master images are never touched.
# Owner:        cla / afoe
# Version:      0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-27| 0.11| Descriptor size $2000 (system stack in the descriptor)                   | cla
# 26-11-28| 0.12| Descriptor size $FE0 from the init stack size ($400 + $5DC + $600)       | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: tools/login_shell_test.sh [atomic|development]   (default: development)
# Environment (optional): FLUX, REFBOOT, OS9, MWOS, Q9_TEST_TIMEOUT, Q9_KEEP_TEST_WORK=1 (keep
#   the work directory), Q9M_TRACEBOOT (default 1)
# Output: "ok"/"FAIL" per check; exit 0 only if everything passed.
#--------------------------------------------------------------------------------------------------

set -u
VARIANT=${1:-development}
case "$VARIANT" in atomic|development) ;; *) echo "ERROR: variant must be atomic or development" >&2; exit 2 ;; esac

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
for c in echo dir date setime; do [ -f "$CMDSDIR/$c" ] || die "command missing: $CMDSDIR/$c"; done
command -v expect >/dev/null 2>&1 || die "expect missing"

# The directory name holds only digits and lower case letters: the emulator prints the image
# path, and upper case letters in it once triggered markers too early.
tag=$(echo "$VARIANT" | cut -c1-3)
WORK="${TMPDIR:-/tmp}/q9_login_${tag}_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
if [ "${Q9_KEEP_TEST_WORK:-0}" = 1 ]; then echo "KEEP_WORK=$WORK"; else trap 'rm -rf "$WORK"' EXIT; fi

# 1. Build the kernel (real start: Q9M_BOOT=sysgo).
Q9M_KERNEL_VARIANT=$VARIANT Q9M_BOOT=sysgo Q9M_TRACEBOOT=${Q9M_TRACEBOOT:-1} "$KDIR/build.sh" "$WORK/kb" > "$WORK/build.log" 2>&1
brc=$?
if [ $brc -ne 0 ] || [ ! -f "$WORK/kb/q9kernel" ] || grep -qE 'operand size|Errors: 0*[1-9]|^ERROR:|BUILD ABORTED' "$WORK/build.log"; then
    tail -12 "$WORK/build.log" | sed 's/^/        /'
    die "[$VARIANT] kernel build failed"
fi
ksize=$(wc -c < "$WORK/kb/q9kernel" | tr -d ' ')

# 2. Image: boot file (reference with our kernel), then the file system. os9p2 is an extension
#    module named in the extension list of the init module; mkbootfile.sh appends
#    Q9_BOOT_MODULES only with --disk.
IMG="$WORK/img.hda"
"$OS9" format -q -k -nQ9TEST -bs512 -l32768 -c32 "$IMG" > "$WORK/format.log" 2>&1 || die "[$VARIANT] os9 format"
Q9_BOOT_MODULES="$WORK/kb/os9p2" Q9M_BUILD_DIR="$WORK/kb" "$KDIR/tools/mkbootfile.sh" --disk "$REFBOOT" "$IMG" > "$WORK/mkboot.log" 2>&1 \
    || { tail -5 "$WORK/mkboot.log"; die "[$VARIANT] mkbootfile.sh"; }
"$OS9" makdir "$IMG,CMDS" >/dev/null 2>&1 || die "[$VARIANT] makdir CMDS"
"$OS9" makdir "$IMG,SYS" >/dev/null 2>&1 || die "[$VARIANT] makdir SYS"
for c in echo dir date setime; do
    "$OS9" copy "$CMDSDIR/$c" "$IMG,CMDS/$c" >/dev/null 2>&1 || die "[$VARIANT] copy $c"
    "$OS9" attr -q -e -pe "$IMG,CMDS/$c" >/dev/null 2>&1 || true
done
for c in icptsleep icptrte icptwait waitkid trapfail tlinkerr dbgchild dbgtest semchild semtest alarmtest p2test \
         setsystest timetest irqtest sysdbgtest cmemtest uaccttest iomvtest; do
    "$OS9" copy "$WORK/kb/$c" "$IMG,CMDS/$c" >/dev/null 2>&1 || die "[$VARIANT] copy $c"
    "$OS9" attr -q -e -pe "$IMG,CMDS/$c" >/dev/null 2>&1 || true
done
# Script for "mshell <loop" (input redirected from a file).
printf 'echo script one\recho script two\r' > "$WORK/loop"
"$OS9" copy "$WORK/loop" "$IMG,loop" >/dev/null 2>&1 || die "[$VARIANT] copy loop"
# Text files with CR line ends. Empty password: user q9test.
printf '* Q9 regress startup\rchx /dd/CMDS\rchd /dd\rsetime 26/10/15 12:00:00\r' > "$WORK/startup"
printf 'q9test,,0.0,128,/dd/CMDS,/dd,mshell -l\r' > "$WORK/password"
printf 'Q9 regression image\r' > "$WORK/motd"
for f in startup password motd; do
    "$OS9" copy "$WORK/$f" "$IMG,SYS/$f" >/dev/null 2>&1 || die "[$VARIANT] copy SYS/$f"
done

# 3. Emulator run.
dump="$FLUX/local_images/q9dbg_dump.txt"
rm -f "$dump"
( cd "$FLUX" && Q9_TEST_TIMEOUT="${Q9_TEST_TIMEOUT:-90}" \
    expect -f "$KDIR/tools/run_login_test.exp" "$FLUX" "$IMG" "$WORK/console.log" \
    > "$WORK/expect.out" 2>&1 )
erc=$?
cp "$WORK/console.log" /tmp/last_console.log 2>/dev/null || true
cp "$WORK/expect.out" /tmp/last_expect.out 2>/dev/null || true
if [ $erc -ne 0 ]; then
    grep -a "LOGIN-TEST" "$WORK/expect.out" "$WORK/console.log" 2>/dev/null | head -3 | sed 's/^[^:]*://'
    echo "        last console lines:"; tr -d '\r' < "$WORK/console.log" | grep -av '^\s*$' | tail -8 | cut -c1-120 | sed 's/^/        /'
    die "[$VARIANT] boot/login/commands ($erc)"
fi

# 4. Check the output.
python3 - "$WORK/console.log" "$VARIANT" "$ksize" <<'PY' || exit 1
import re
import sys

log, variant, ksize = sys.argv[1], sys.argv[2], sys.argv[3]
raw = open(log, 'rb').read().decode('latin1').replace('\r', '')
# Trace lines of the development kernel (]Q$SRqMem, M A ...) and prompts lie between the lines.
NOISE = re.compile(r'^\s*(\][FQ]\$|M [APF] r=|\[q9dbg\]|\$ ?$)')


def rawblock(n):
    """Unfiltered text between the markers of block n (a child shell writes its own "$ ")."""
    m = re.search(r'\nzq9b%d\n(.*?)\nzq9e%d' % (n, n), raw, re.S)
    return m.group(1) if m else None


def block(n):
    """Text of block n without trace lines, prompts and the terminal echo of the typed line."""
    t = rawblock(n)
    if t is None:
        return None
    return '\n'.join(l for l in t.split('\n') if not NOISE.match(l) and not l.lstrip().startswith('$ '))


bad = []


def check(name, cond, detail=''):
    """Prints ok/FAIL for one check and records failures."""
    print(('ok    ' if cond else 'FAIL  ') + '[%s] %s%s' % (variant, name, (' -- ' + detail) if (detail and not cond) else ''))
    if not cond:
        bad.append(name)


def lines_of(b):
    return [l.strip() for l in (b or '').split('\n')]


def fields(b, kinds):
    out = {}
    for l in lines_of(b):
        m = re.match(r'^(.+?) (%s)=([0-9A-F]{4})\s*$' % kinds, l)
        if m:
            out[m.group(1)] = (m.group(2), m.group(3))
    return out


B = {n: block(n) for n in range(1, 21)}
check('kernel build (%s bytes), boot, tsmon, login' % ksize, 'logged on' in raw)
check('echo: output "q9 regress ok"', B[1] is not None and 'q9 regress ok' in lines_of(B[1]), repr(B[1]))
check('pd: prints the data directory /dd', B[2] is not None and '/dd' in lines_of(B[2]), repr(B[2]))
check('dir /dd/SYS: motd, password, startup', {'motd', 'password', 'startup'} <= set(re.findall(r'[A-Za-z0-9_.]+', B[3] or '')), repr(B[3]))
check('date: year and time', B[4] is not None and re.search(r'20\d\d', B[4]) and re.search(r'\d+:\d\d', B[4]), repr(B[4]))
check('icptsleep: a pending signal is delivered at Q$Sleep', B[5] is not None and 'intercept ok' in B[5] and 'sleep done' in B[5], repr(B[5]))
check('icptrte: a second signal is delivered at Q$RTE', B[6] is not None and all(w in B[6] for w in ('h32', 'h33', 'main done')), repr(B[6]))
check('icptwait: Q$Wait with a pending signal', B[7] is not None and all(w in B[7] for w in ('w intercept', 'wait signal ok', 'child reaped')), repr(B[7]))
r8 = rawblock(8)
check('mshell <loop: script from redirected input', r8 is not None and 'script one' in r8 and 'script two' in r8, repr(r8))
check('tlinkerr: Q$TLink error paths (init error twice, memory shortage, undo)',
      B[9] is not None and all(w in B[9] for w in ('tlink init err=A5', 'tlink init again err=A5', 'tlink mem err=CF', 'tlinkerr done 00')), repr(B[9]))
check('dbgtest: Q$DFork/Q$DExec/Q$DExit live (single step, breakpoints, errors)',
      B[10] is not None and all(w in B[10] for w in (
          'dfork err=00', 'step1 executed=02', 'step1 remaining=00', 'step1 d3=01', 'step1 pc+=04', 'step2 d3=02', 'step2 pc+=06',
          'run carry=01', 'dexit err=00', 'dexit again err=E0', 'bp executed=04', 'bp remaining=00', 'bp d3=03', 'bp pc+=08',
          'bp2 executed=05', 'bp2 remaining=63', 'bp2 pc+=0A', 'bad pid err=E0', 'dexit2 err=00', 'dbgtest done 00')), repr(B[10]))
sem = lines_of(B[11])
sem_ok = B[11] is not None and all(w in sem for w in (
    'reserve z=01', 'child A blocking', 'child B blocking', 'queue length=02', 'bad op err=D0', 'bad ptr err=D2', 'v err=00',
    'child A acquired', 'child B acquired', 'wait1 status=00', 'wait2 status=00', 'queue length end=00', 'semtest done 00'))
sem_order = sem_ok and sem.index('child A blocking') < sem.index('child B blocking') < sem.index('v err=00') \
    < sem.index('child A acquired') < sem.index('child B acquired')
check('semtest: Q$Sema P/V live with two waiting children, FIFO wake order', sem_ok and sem_order, repr(B[11]))


def alarm_val(name):
    m = re.search(r'^' + re.escape(name) + r'=([0-9A-F]{2})$', B[12] or '', re.M)
    return m.group(1) if m else None


alarm_expect = (('set elapsed', ('02', '03')), ('set sig', ('28',)), ('set256 elapsed', ('02', '03')), ('cycle elapsed', ('03', '04')),
                ('cycle count', ('03',)), ('cycle stopped', ('01',)), ('reset elapsed', ('01', '02')), ('reset sig', ('29',)),
                ('delete all stays', ('01',)), ('delete bad err', ('00',)), ('atjul elapsed', ('02', '03', '04')),
                ('atdate elapsed', ('02', '03', '04')), ('set zero err', ('D2',)), ('bad func err', ('D0',)), ('reset bad err', ('D2',)))
alarm_bad = [n for n, ok in alarm_expect if alarm_val(n) not in ok]
if not re.search(r'^alarmtest done 00$', B[12] or '', re.M):
    alarm_bad.append('alarmtest done 00')
check('alarmtest: Q$Alarm matrix live (set, 1/256 s, cycle, delete, reset, at Julian, at date, errors)', B[12] is not None and not alarm_bad,
      'different: %s in %r' % (', '.join('%s=%s' % (n, alarm_val(n)) for n in alarm_bad), B[12]))
if variant == 'development':
    ext_ok = all(re.search(r'^!%s (?i:%s)\s*$' % (c, n), raw, re.M) for c, n in (('X', 'os9p2'), ('x', 'syscache'), ('x', 'ssm'), ('x', 'fpu')))
    check('extension scan: os9p2 called, syscache/ssm/fpu skipped on purpose, missing entries without effect', ext_ok,
          '; '.join(l for l in raw.split('\n') if l.startswith('!X') or l.startswith('!x'))[:200])
check('p2test: extension module os9p2 ran at boot, service $70 and its static memory',
      B[13] is not None and all(w in lines_of(B[13]) for w in ('p2 svc=42', 'p2 svc again=42', 'p2 unknown err=D0', 'p2test done 00')), repr(B[13]))
ss = fields(B[14], 'ok|err')
ss_want = [('init', ('ok', '0001')), ('totram', ('ok', '0001')), ('procsz', ('ok', '0FE0')), ('minpty now', ('ok', '0005')),
           ('maxage now', ('ok', '00C8')), ('unknown', ('err', '00D0')), ('init wr', ('err', '00E1')), ('size3', ('err', '00E1')),
           ('tslice', ('ok', '0002')), ('setsystest done', ('ok', '0000'))]
ss_bad = [n for n, v in ss_want if ss.get(n) != v]
for a, b in (('minpty0', 'minpty wr'), ('minpty0', 'minpty back'), ('maxage0', 'maxage wr'), ('maxage0', 'maxage back')):
    if a not in ss or ss.get(a) != ss.get(b) or ss[a][0] != 'ok':
        ss_bad.append('%s==%s' % (a, b))
if ss.get('minpty rs', ('', ''))[0] != 'ok' or ss.get('maxage rs', ('', ''))[0] != 'ok':
    ss_bad.append('rs')
check('setsystest: Q$SetSys reads init/total RAM/descriptor size, writes and restores min priority/max age, errors',
      B[14] is not None and not ss_bad, 'different: %s in %r' % (', '.join(ss_bad), B[14]))
tt = fields(B[15], 'ok|rate|err|ticks')
tt_want = [('fmt0', ('ok', '0000')), ('fmt1', ('ok', '0000')), ('fmt2', ('rate', '0064')), ('fmt3', ('rate', '0064')),
           ('d3keep', ('ok', 'BABE')), ('fmt4', ('err', '00E1')), ('timetest done', ('ok', '0000'))]
tt_bad = [n for n, v in tt_want if tt.get(n) != v]
if 'subsec' not in tt or tt['subsec'][0] != 'ticks':
    tt_bad.append('subsec')
elif not (20 <= int(tt['subsec'][1], 16) <= 60):
    tt_bad.append('subsec=%d' % int(tt['subsec'][1], 16))
check('timetest: Q$Time formats 0..3, day of week, ticks, D3 untouched, parameter error, sub second alarm',
      B[15] is not None and not tt_bad, 'different: %s in %r' % (', '.join(tt_bad), B[15]))
it = lines_of(B[16])
check('irqtest: Q$IRQ/Q$FIRQ with real device sources (UART, timer) and the minimal fast prolog',
      B[16] is not None and all(any(w in l for l in it) for w in ('firq ticks=', 'coexist ticks=', 'dereg ok=0000', 'duart firq ok=0000', 'irqtest done 00')), repr(B[16]))
sd = fields(B[17], 'ok|err')
sd_want = [('pwrman', ('ok', '0000')), ('sysdbg read', ('ok', '0000')), ('user permit', ('err', '00A4')), ('missing', ('err', '00D0')),
           ('trampoline', ('ok', '0000')), ('sysdbgtest done', ('ok', '0000'))]
sd_bad = [n for n, v in sd_want if sd.get(n) != v]
check('sysdbgtest: Q$SysDbg trampoline, permission, missing debugger, Q$PwrMan',
      B[17] is not None and not sd_bad, 'different: %s in %r' % (', '.join(sd_bad), B[17]))
cm = lines_of(B[18])
check('cmemtest: Q$SRqCMem colored memory and D1 kept',
      B[18] is not None and all(any(w in l for l in cm) for w in ('cmem0 ok=0000', 'rtmem0 ok=0000', 'cmem1 ok=0001', 'rtmem1 ok=0000',
                                                                 'cmemmax ok=0000', 'cmemtest done')), repr(B[18]))
check('uaccttest: Q$UAcct at fork/chain/exit, (A0) = descriptor, a fork error ends the child with D1',
      B[19] is not None and all(w in lines_of(B[19]) for w in ('ua fork=01', 'ua exit=01', 'ua pid=01', 'ua st=00', 'ua fail st=EE',
                                                             'ua chain=01', 'ua chain st=00', 'uaccttest done 00')), repr(B[19]))
check('iomvtest: call contract kernel <-> external service live (A6=0, A4=process, R$a7, A3, A0, depth, carry/D1, frame back)',
      B[20] is not None and all(w in lines_of(B[20]) for w in ('vt in=FF', 'vt ok cc=00', 'vt d1=11', 'vt a1=01', 'vt keep=01',
                                                             'vt err cc=01', 'vt err d1=E7', 'iomvtest done 00')), repr(B[20]))
regchk = [l.strip() for l in raw.split('\n') if l.startswith('!R ')]
check('no register preservation report (!R)', not regchk, '; '.join(regchk[:3]))
body = '\n'.join(x for x in B.values() if x)
errs = [e for e in ('Error #', "can't", 'Unhandled', 'syntax error', 'E$') if e in body]
check('no error message in the command output', not errs, ' '.join(errs))
sys.exit(1 if bad else 0)
PY
prc=$?
# 5. Emulator dump: no exception. The dump line is written by the emulator ("Vektor=0 (Fmt").
if [ -f "$dump" ]; then
    if grep -q 'Vektor=0 (Fmt' "$dump"; then echo "ok    [$VARIANT] debug dump: vector 0 (no exception)"
    else echo "FAIL  [$VARIANT] debug dump reports an exception: $(grep -m1 'Vektor=' "$dump")"; prc=1; fi
else
    echo "FAIL  [$VARIANT] no debug dump written"; prc=1
fi
[ $prc -eq 0 ] && echo "ALL TESTS OK (login_shell_test.sh $VARIANT)"
exit $prc
