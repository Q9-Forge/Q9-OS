#!/usr/bin/env python3
"""Exercise a Q9 x86 boot against a disposable, populated OS-9000 RBF image.

Arguments: q9boot.elf Q9Boot image. The image must contain SYS/motd, CMDS/dir and
CMDS/list. QEMU snapshot mode prevents changes to the image. Reading only: the write
path is covered by qemu_os9000_write.py.
Build the system with Q9X_SYSGO_PARAMS=once (tools/image/x86/mk_x86_image.sh), so that
sysgo shuts down after the shell exits.
"""
import select
import subprocess
import sys
import time
import os

if len(sys.argv) != 4:
    raise SystemExit('usage: qemu_os9000_read.py q9boot.elf Q9Boot image')
cmd = ['qemu-system-i386', '-machine', 'pc', '-cpu', 'qemu32', '-m', '64',
       '-kernel', sys.argv[1], '-initrd', sys.argv[2], '-drive',
       f'file={sys.argv[3]},format=raw,if=ide,index=0,snapshot=on',
       '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-no-reboot']
process = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT)
commands = [b'list /dd/SYS/motd\r', b'dir -e /dd\r', b'dir /dd/CMDS\r', b'exit\r']
data = b''
prompts = 0
sent = 0
deadline = time.monotonic() + 40
try:
    while time.monotonic() < deadline:
        ready, _, _ = select.select([process.stdout], [], [], 0.5)
        if ready:
            part = os.read(process.stdout.fileno(), 65536)
            if not part:
                break
            data += part
            new_prompts = data.count(b'q9$ ')
            if new_prompts > prompts and sent < len(commands):
                process.stdin.write(commands[sent]); process.stdin.flush()
                sent += 1
                prompts = new_prompts
            if b'all processes ended' in data:
                break
        if process.poll() is not None:
            break
finally:
    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=3)
    except subprocess.TimeoutExpired:
        process.kill(); process.wait()
text = data.decode('latin1')
print(text)
for required in ('q9$ list /dd/SYS/motd', 'Directory of /dd', 'CMDS', 'SYS',
                 'Directory of /dd/CMDS', 'list', 'all processes ended'):
    if required not in text:
        raise SystemExit(f'FAIL: missing {required!r}')
if 'invalid directory name' in text or 'unable to open' in text:
    raise SystemExit('FAIL: unable to read OS-9000 image')
print('OS-9000 QEMU read test: OK')
