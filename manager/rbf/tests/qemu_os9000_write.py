#!/usr/bin/env python3
"""Write to an OS-9000 RBF volume from a running Q9 x86 system and check the result on the host.

Arguments: q9boot.elf Q9Boot image rbf-tool. The image (changed in place: use a copy) must contain
SYS/motd, q9boot and CMDS/{makdir,copy,list,dir,del,rename,setime}. Build the system with
Q9X_SYSGO_PARAMS=once (tools/image/x86/mk_x86_image.sh). In Q9 the test sets the clock, creates a directory,
copies a small file and the 120 KB q9boot (several segments), lists them, creates and deletes a
file, overwrites existing files (SS_Size) and renames one (SS_Rename); the host tool rbf then
extracts the volume and compares the contents.
"""
import datetime
import os
import struct
import pathlib
import select
import subprocess
import sys
import tempfile
import time

if len(sys.argv) != 5:
    raise SystemExit('usage: qemu_os9000_write.py q9boot.elf Q9Boot image rbf-tool')
elf, boot, image, tool = sys.argv[1:]
cmd = ['qemu-system-i386', '-machine', 'pc', '-cpu', 'qemu32', '-m', '64', '-kernel', elf,
       '-initrd', boot, '-drive', f'file={image},format=raw,if=ide,index=0',
       '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-no-reboot']
commands = [b'setime -d 26 12 12 21 30 00\r', b'makdir /dd/neu\r', b'copy /dd/SYS/motd /dd/neu/m1\r', b'copy /dd/q9boot /dd/neu/big\r',
            b'list /dd/neu/m1\r', b'dir -e /dd/neu\r', b'copy /dd/SYS/motd /dd/neu/tmp\r',
            b'del /dd/neu/tmp\r', b'copy /dd/q9boot /dd/neu/m1\r', b'copy /dd/SYS/motd /dd/neu/m1\r',
            b'copy /dd/SYS/motd /dd/neu/m1\r', b'rename /dd/neu/m1 renamed\r', b'dir /dd/neu\r', b'exit\r']
process = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
data = b''
sent = 0
deadline = time.monotonic() + 90
try:
    while time.monotonic() < deadline:
        ready, _, _ = select.select([process.stdout], [], [], 0.5)
        if ready:
            part = os.read(process.stdout.fileno(), 65536)
            if not part:
                break
            data += part
            if data.count(b'q9$ ') > sent and sent < len(commands):
                for ch in commands[sent]:                  # COM1 without flow control
                    process.stdin.write(bytes([ch])); process.stdin.flush(); time.sleep(0.01)
                sent += 1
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
for required in ('Directory of /dd/neu', 'all processes ended', '26/12/12 2130'):
    if required not in text:
        raise SystemExit(f'FAIL: missing {required!r}')
for bad in ("can't", 'error', 'unable'):
    if bad in text.split('q9$ makdir', 1)[-1]:
        raise SystemExit(f'FAIL: {bad!r} in the output of the write commands')
with tempfile.TemporaryDirectory() as tmp:
    out = pathlib.Path(tmp) / 'out'
    subprocess.run([tool, 'extract', image, str(out)], check=True)
    if (out / 'neu' / 'renamed').read_bytes() != (out / 'SYS' / 'motd').read_bytes():
        raise SystemExit('FAIL: /dd/neu/renamed differs from /dd/SYS/motd')
    if (out / 'neu' / 'm1').exists():
        raise SystemExit('FAIL: /dd/neu/m1 still exists after rename')
    if (out / 'neu' / 'big').read_bytes() != (out / 'q9boot').read_bytes():
        raise SystemExit('FAIL: /dd/neu/big differs from /dd/q9boot')
    stamp = int(datetime.datetime(2026, 12, 12, 21, 30, tzinfo=datetime.timezone.utc).timestamp())
    with open(image, 'rb') as disk:                 # FD of /dd/neu/big: owner and time stamps
        ident = disk.read(512)
        block = struct.unpack_from('<H', ident, 20)[0]
        root = struct.unpack_from('<I', ident, 40)[0]
        def fd_of(lsn):
            disk.seek(lsn * block); return disk.read(block)
        def entry(dir_lsn, name):
            fd = fd_of(dir_lsn); size = struct.unpack_from('<I', fd, 20)[0]
            data = b''
            if struct.unpack_from('<I', fd, 8)[0] & 0x10000:
                data = fd[48:48 + size]
            else:
                off = 48
                while len(data) < size:
                    start, count = struct.unpack_from('<II', fd, off); off += 8
                    if not count: break
                    disk.seek(start * block); data += disk.read(count * block)
            for pos in range(0, size, 64):
                if data[pos:pos + 44].split(b'\0')[0] == name:
                    return struct.unpack_from('<I', data, pos + 60)[0]
            raise SystemExit(f'FAIL: {name!r} not found')
        fd = fd_of(entry(entry(root, b'neu'), b'big'))
        ctime, atime, mtime, utime = struct.unpack_from('<4I', fd, 24)
        if not all(stamp <= t < stamp + 120 for t in (ctime, atime, mtime, utime)):
            raise SystemExit(f'FAIL: time stamps of /dd/neu/big {ctime} {atime} {mtime} {utime}')
    if (out / 'neu' / 'tmp').exists():
        raise SystemExit('FAIL: /dd/neu/tmp was not deleted')
if subprocess.run([tool, 'check', '-?'], capture_output=True).returncode == 0:
    check = subprocess.run([tool, 'check', image], capture_output=True, text=True)
    print(check.stdout.strip())
    if check.returncode:
        raise SystemExit('FAIL: rbf check reports an inconsistent volume')
print('OS-9000 QEMU write test: OK')
