#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         test_full_image.py
# Description:  Boots the full RV64 image (tools/image/riscv64/mk_full_image.sh) in
#               qemu-system-riscv64 with a DriveWire server on a copy of its RFM/DD (the image
#               stays unchanged) and checks the shell, commands, /dd (CMDS, SYS, DEFS, manual
#               pages) and the SYS data.
#               Usage: tools/image/riscv64/test_full_image.py <image directory>
#               Environment: Q9R_DRIVEWIRE_SERVER (default ../DriveWire/swift/.build/release/
#               drivewire-server beside Q9-OS)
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
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
if len(sys.argv) < 2:
    raise SystemExit('usage: test_full_image.py <image directory>')
IMG = Path(sys.argv[1]).resolve()
PROMPT = b'q9$ '
QEMU = shutil.which('qemu-system-riscv64') or '/opt/homebrew/bin/qemu-system-riscv64'
SERVER = os.environ.get('Q9R_DRIVEWIRE_SERVER',
                        str(ROOT.parent / 'DriveWire/swift/.build/release/drivewire-server'))
work = Path(tempfile.mkdtemp(prefix='q9rv64test_'))
if subprocess.run(['cp', '-c', '-R', str(IMG / 'RFM'), str(work / 'RFM')]).returncode:
    shutil.copytree(IMG / 'RFM', work / 'RFM')
with socket.socket() as s:
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
dw = subprocess.Popen([SERVER, '--tcp-port', str(port), '--rfm-root', str(work / 'RFM')],
                      stdout=(work / 'drivewire.log').open('wb'), stderr=subprocess.STDOUT)
for _ in range(100):
    try:
        socket.create_connection(('127.0.0.1', port), timeout=0.1).close()
        break
    except OSError:
        time.sleep(0.05)
log = (work / 'console.log').open('wb')
p = subprocess.Popen([QEMU, '-machine', 'virt', '-cpu', 'rv64', '-m', '128M', '-bios', 'none',
                      '-kernel', str(IMG / 'q9riscv64.elf'), '-display', 'none', '-serial', 'stdio',
                      '-monitor', 'none', '-global', 'virtio-mmio.force-legacy=false',
                      '-device', 'virtio-serial-device', '-chardev', f'socket,id=dw,host=127.0.0.1,port={port}',
                      '-device', 'virtconsole,chardev=dw'],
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
    check('boot to the q9$ prompt', wait(PROMPT, 0, 90), buf.decode(errors='replace')[-300:])
    o = run('mdir'); check('mdir lists the boot modules', 'rfm' in o and 'sysgo' in o, o)
    o = run('dir /dd'); check('dir /dd shows CMDS, SYS, DEFS', all(x in o for x in ('CMDS', 'SYS', 'DEFS')), o)
    o = run('dir /dd/CMDS'); check('dir /dd/CMDS shows the commands', 'qsort' in o and 'dir' in o, o)
    o = run('list /dd/SYS/motd'); check('list /dd/SYS/motd', 'Q9 Operating System' in o, o)
    o = run('list /dd/SYS/errmsg'); check('list /dd/SYS/errmsg', 'E$PNNF' in o, o)
    o = run('list /dd/SYS/MAN/EN/qsort.1'); check('manual page /dd/SYS/MAN/EN/qsort.1', 'qsort' in o and 'error' not in o, o)
    o = run('list /dd/DEFS/Q9/stdio.h'); check('header /dd/DEFS/Q9/stdio.h', 'printf' in o, o)
    o = run('qsort -?'); check('qsort runs', 'qsort' in o and 'error' not in o, o)
    o = run('procs'); check('procs', 'q9sh' in o or 'sysgo' in o, o)
finally:
    p.kill()
    dw.kill()
    log.close()
n = sum(checks)
print(f'{n}/{len(checks)} checks passed; console {work}/console.log')
sys.exit(0 if n == len(checks) else 1)
