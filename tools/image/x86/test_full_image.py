#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         test_full_image.py
# Description:  Boots the full x86 image (tools/image/x86/mk_full_image.sh) in qemu-system-i386
#               (disk in snapshot mode, the image stays unchanged) and checks the shell, commands,
#               the RBF tree (CMDS, SYS, DEFS, manual pages) and the SYS data.
#               Usage: tools/image/x86/test_full_image.py <image directory>
# Owner:        afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-12| 0.10| Initial version                                                          | afoe
# 26-12-13| 0.11| extract_rbf_file.py from tools/image/common                              | cla
#---------+-----+--------------------------------------------------------------------------+------
import os
import select
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
if len(sys.argv) < 2:
    raise SystemExit('usage: test_full_image.py <image directory>')
IMG = Path(sys.argv[1]).resolve()
PROMPT = b'q9$ '
QEMU = shutil.which('qemu-system-i386') or '/opt/homebrew/bin/qemu-system-i386'
work = Path(tempfile.mkdtemp(prefix='q9x86test_'))
subprocess.run([sys.executable, str(HERE.parent / 'common' / 'extract_rbf_file.py'), str(IMG / 'disk.img'), '/dd/q9boot',
                str(work / 'q9boot')], check=True, stdout=subprocess.DEVNULL)
log = (work / 'console.log').open('wb')
p = subprocess.Popen([QEMU, '-machine', 'pc', '-cpu', 'qemu32', '-m', '64', '-kernel', str(IMG / 'q9boot.elf'),
                      '-initrd', str(work / 'q9boot'), '-drive',
                      f'file={IMG / "disk.img"},format=raw,if=ide,index=0,snapshot=on',
                      '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-no-reboot'],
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
    for ch in cmd.encode() + b'\r':  # COM1 without flow control: pace the input
        p.stdin.write(bytes([ch]))
        p.stdin.flush()
        time.sleep(0.01)
    ok = wait(PROMPT, start + len(cmd), timeout)
    out = buf[start:].decode(errors='replace').replace('\r', '\n')
    out = out.split('\n', 1)[1] if '\n' in out else ''  # drop the echo of the command line
    return out if ok else out + '\n<<TIMEOUT>>'


checks = []


def check(name: str, cond: bool, detail: str = '') -> None:
    checks.append(cond)
    print(('ok    ' if cond else 'FAIL  ') + name + ('' if cond else f'  [{detail.strip()[-300:]}]'))


try:
    check('boot and startup to the q9$ prompt', wait(PROMPT, 0, 60), buf.decode(errors='replace')[-300:])
    o = run('mdir'); check('mdir lists the boot modules', 'rbata' in o and 'sysgo' in o, o)
    o = run('dir /dd'); check('dir /dd shows CMDS, SYS, DEFS', all(x in o for x in ('CMDS', 'SYS', 'DEFS')), o)
    o = run('dir /dd/CMDS'); check('dir /dd/CMDS shows the commands', 'qsort' in o and 'q9sh' in o, o)
    o = run('list /dd/SYS/motd'); check('list /dd/SYS/motd', 'Q9 Operating System' in o, o)
    o = run('list /dd/SYS/errmsg'); check('list /dd/SYS/errmsg', 'E$PNNF' in o, o)
    o = run('list /dd/SYS/MAN/EN/qsort.1'); check('manual page /dd/SYS/MAN/EN/qsort.1', 'qsort' in o and 'error' not in o, o)
    o = run('list /dd/DEFS/Q9/stdio.h'); check('header /dd/DEFS/Q9/stdio.h', 'printf' in o, o)
    o = run('qsort -?'); check('qsort runs', 'qsort' in o and 'error' not in o, o)
    o = run('procs'); check('procs', 'q9sh' in o or 'sysgo' in o, o)
    check('startup ran (/dd/SYS/startup)', 'startup complete' in buf.decode(errors='replace'))
    o = run('list /dd/SYS/password'); check('list /dd/SYS/password', 'guest' in o, o)
finally:
    p.kill()
    log.close()
n = sum(checks)
print(f'{n}/{len(checks)} checks passed; console {work}/console.log')
sys.exit(0 if n == len(checks) else 1)
