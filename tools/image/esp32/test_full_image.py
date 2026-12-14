#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         test_full_image.py
# Description:  Boots the full ESP32 flash image (tools/image/esp32/mk_full_image.sh) in the
#               Espressif QEMU (-M esp32, flash in snapshot mode) and checks the shell, commands, the
#               RBF flash tree (CMDS, SYS, DEFS, manual pages) and the SYS data.
#               Usage: tools/image/esp32/test_full_image.py <image directory>
#               Environment: Q9E_QEMU (qemu-system-xtensa of Espressif)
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
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

if len(sys.argv) < 2:
    raise SystemExit('usage: test_full_image.py <image directory>')
IMG = Path(sys.argv[1]).resolve()
work = Path(tempfile.mkdtemp(prefix='q9esp32test_'))
path = str(work / 'uart')
qemu = subprocess.Popen([os.environ.get('Q9E_QEMU', 'qemu-system-xtensa'), '-M', 'esp32', '-display', 'none',
                         '-monitor', 'none', '-chardev', f'socket,id=uart,path={path},server=on,wait=on',
                         '-serial', 'chardev:uart', '-drive',
                         f'file={IMG / "q9esp32-flash.bin"},if=mtd,format=raw,snapshot=on'],
                        stdout=(work / 'qemu.log').open('wb'), stderr=subprocess.STDOUT)
for _ in range(100):
    if os.path.exists(path):
        break
    time.sleep(0.1)
uart = socket.socket(socket.AF_UNIX)
uart.connect(path)
uart.settimeout(0.2)
log = (work / 'console.log').open('wb')
buf = b''


def run(cmd=None, timeout=60.0) -> str:
    global buf
    start = len(buf)
    if cmd is not None:
        uart.sendall(cmd.encode() + b'\r')
    end = time.time() + timeout
    while buf.find(b'q9$ ', start + (len(cmd) if cmd else 0)) < 0 and time.time() < end:
        try:
            chunk = uart.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
        log.write(chunk)
        log.flush()
    out = buf[start:].decode(errors='replace').replace('\r', '\n')
    if cmd is not None:
        out = out.split('\n', 1)[1] if '\n' in out else ''
    return out if b'q9$ ' in buf[start:] else out + '\n<<TIMEOUT>>'


checks = []


def check(name, cond, detail=''):
    checks.append(cond)
    print(('ok    ' if cond else 'FAIL  ') + name + ('' if cond else f'  [{detail.strip()[-300:]}]'))


try:
    o = run(None, 120); check('boot to the q9$ prompt', '<<TIMEOUT>>' not in o, o)
    o = run('dir /dd'); check('dir /dd shows CMDS, SYS, DEFS', all(x in o for x in ('CMDS', 'SYS', 'DEFS')), o)
    check('reserved Q9Boot and Q9Boot.new banks', 'Q9Boot' in o.split() and 'Q9Boot.new' in o.split(), o)
    o = run('dir /dd/CMDS'); check('dir /dd/CMDS shows the commands', 'qsort' in o, o)
    o = run('list /dd/SYS/motd'); check('list /dd/SYS/motd', 'Q9 Operating System' in o, o)
    o = run('list /dd/SYS/errmsg'); check('list /dd/SYS/errmsg', 'E$PNNF' in o, o)
    o = run('list /dd/SYS/MAN/EN/qsort.1'); check('manual page /dd/SYS/MAN/EN/qsort.1', 'qsort' in o and 'error' not in o, o)
    o = run('list /dd/DEFS/Q9/stdio.h'); check('header /dd/DEFS/Q9/stdio.h', 'printf' in o, o)
    o = run('qsort -?'); check('qsort runs', 'qsort' in o and 'error' not in o, o)
finally:
    qemu.kill()
    log.close()
n = sum(checks)
print(f'{n}/{len(checks)} checks passed; console {work}/console.log')
sys.exit(0 if n == len(checks) else 1)
