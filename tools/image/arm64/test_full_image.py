#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         test_full_image.py
# Description:  Boots the full ARM64 image (tools/image/arm64/mk_full_image.sh) with Q9-Flux
#               flux-q9-arm64 on an APFS/plain copy of its /dd and checks system commands, QCC-built
#               commands, SYS data, manual pages, the native compiler (compile and run a program)
#               and qmake. The image directory itself stays unchanged.
#               Usage: tools/image/arm64/test_full_image.py <image directory> [work directory]
#               Environment: Q9_FLUX (Q9-Flux checkout, default ../Q9-Flux beside Q9-OS)
# Owner:        afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-12| 0.10| Initial version                                                          | afoe
#---------+-----+--------------------------------------------------------------------------+------
import os
import shutil
import subprocess
import sys
import time
import select
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
FLUX = Path(os.environ.get('Q9_FLUX', ROOT.parent / 'Q9-Flux'))
if len(sys.argv) < 2:
    raise SystemExit('usage: test_full_image.py <image directory> [work directory]')
DIST = Path(sys.argv[1]).resolve()
WORK = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(tempfile.mkdtemp(prefix='q9arm64test_'))
PROMPT = b'q9$ '
HELLO = '#include <stdio.h>\n\nint main(void)\n{\n    puts("hello from native qcc");\n    return 0;\n}\n'

if WORK.exists():
    shutil.rmtree(WORK)
WORK.mkdir(parents=True)
if subprocess.run(['cp', '-c', '-R', str(DIST / 'DD'), str(WORK / 'DD')]).returncode:
    shutil.copytree(DIST / 'DD', WORK / 'DD')
(WORK / 'DD/nativehello.c').write_text(HELLO)
log = (WORK / 'console.log').open('wb')
p = subprocess.Popen([str(FLUX / 'Q9-Flux-PI400/bin/flux-q9-arm64'), '--root', str(WORK / 'DD'),
                      '--image', str(DIST / 'q9boot.elf'), '--memory', '512M'],
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
buf = b''


def wait(marker: bytes, start: int, timeout: float) -> bool:
    global buf
    end = time.time() + timeout
    while time.time() < end:
        if buf.find(marker, start) >= 0:
            return True
        r, _, _ = select.select([p.stdout], [], [], 0.2)
        if r:
            chunk = os.read(p.stdout.fileno(), 4096)
            if not chunk:
                return False
            buf += chunk
            log.write(chunk)
            log.flush()
    return False


def run(cmd: str, timeout: float = 30) -> str:
    start = len(buf)
    p.stdin.write(cmd.encode() + b'\r')
    p.stdin.flush()
    ok = wait(PROMPT, start + len(cmd), timeout)
    out = buf[start:].decode(errors='replace').replace('\r', '')
    out = out.split('\n', 1)[1] if '\n' in out else ''  # drop the echo of the command line
    return out if ok else out + '\n<<TIMEOUT>>'


checks = []


def check(name: str, cond: bool, detail: str = '') -> None:
    checks.append((name, cond))
    print(('ok    ' if cond else 'FAIL  ') + name + ('' if cond else f'  [{detail.strip()[-300:]}]'))


try:
    check('boot to the q9$ prompt', wait(PROMPT, 0, 90), buf.decode(errors='replace')[-300:])
    o = run('mdir'); check('mdir lists modules', 'init' in o and 'q9sh' in o.lower() or 'sysgo' in o, o)
    o = run('dir /dd/CMDS'); check('dir /dd/CMDS shows qcc and cat', 'qcc' in o and 'cat' in o, o)
    o = run('list /dd/SYS/motd'); check('list /dd/SYS/motd', 'Q9 Operating System' in o, o)
    o = run('cat /dd/SYS/errmsg'); check('cat (QCC-built) shows errmsg', 'E$PNNF' in o, o)
    o = run('wc /dd/SYS/motd'); check('wc (QCC-built)', any(ch.isdigit() for ch in o.split('\n', 1)[-1]), o)
    o = run('list /dd/SYS/MAN/EN/qsort.1'); check('manual page /dd/SYS/MAN/EN/qsort.1', 'qsort' in o and 'error' not in o, o)
    o = run('/dd/CMDS_QCC/qsort -?'); check('qsort from CMDS_QCC (QCC-built) runs', 'Usage' in o or 'qsort' in o, o)
    o = run('qcc --version'); check('qcc runs', o.lower().startswith('qcc '), o)
    o = run('qcc -o /dd/CMDS_QCC/nativehello /dd/nativehello.c', 900)
    check('qcc compiles on the target', '<<TIMEOUT>>' not in o and 'error' not in o.lower() and "can't" not in o, o)
    o = run('/dd/CMDS_QCC/nativehello'); check('natively compiled program runs', 'hello from native qcc' in o, o)
    o = run('qmake -?'); check('qmake runs', 'Usage' in o, o)
finally:
    try:
        p.stdin.write(b'halt\r'); p.stdin.flush()
    except Exception:
        pass
    time.sleep(1)
    p.kill()
    log.close()
n = sum(1 for _, c in checks if c)
print(f'{n}/{len(checks)} checks passed; console {WORK}/console.log')
sys.exit(0 if n == len(checks) else 1)
