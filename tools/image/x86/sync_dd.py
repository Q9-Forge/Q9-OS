"""Send only changed distribution files to the dedicated Q9 volume over COM1."""
import argparse
import ctypes
import ctypes.util
import os
from pathlib import Path
import struct
import termios
import tty
import zlib
from serial_install import Link, reboot
from boot_check import check_boot

def compress(data):
    lib = ctypes.util.find_library('lz4')
    if not lib:
        return data
    fn = ctypes.CDLL(lib).LZ4_compress_HC
    buf = ctypes.create_string_buffer(len(data))
    n = fn(data, buf, len(data), len(data), 10)
    return buf.raw[:n] if 0 < n < len(data) else data

def frame(data):
    return data + struct.pack('<I', zlib.crc32(data))

def sync(link, files, report=print):
    link.send(b'ddsync\r')
    link.wait(b'Q9SYNC1H', 12)
    total = 0
    for name, data in files:
        if not 0 < len(data) <= 2**21 or len(name.encode('ascii')) > 95:
            raise ValueError(name)
        raw = compress(data)
        head = frame(struct.pack('<III96s',len(data),zlib.crc32(data),len(raw),name.encode('ascii')))
        last=head
        link.send(head)
        pos = 0
        while True:
            state = chr(link.byte(60))
            if state in 'WS':
                if link.byte()!=ord('H'):
                    raise RuntimeError('Missing header request')
                report(f'{state} {name} ({pos} bytes sent)')
                break
            if state=='R':
                link.send(last)
                continue
            if state!='B' or pos>=len(raw):
                raise RuntimeError(f'{name}: receiver replied {state!r} at {pos}')
            block=raw[pos:pos+4096]
            last=frame(block)
            link.send(last)
            pos+=len(block)
            total+=len(block)
    link.send(frame(bytes(108)))
    if link.byte()!=ord('K'):
        raise RuntimeError('Missing completion')
    link.wait(b'q9$ ',15)
    report(f'Verified files. Sent {total} content bytes.')
    return total

def tree(root):
    paths = sorted(p for p in root.rglob('*') if p.is_file())
    paths.sort(key=lambda p:p.relative_to(root).as_posix()=='SYS/q9ready')
    for path in paths:
        yield path.relative_to(root).as_posix(),path.read_bytes()

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('root',type=Path)
    ap.add_argument('--port',required=True)
    ap.add_argument('--reboot',action='store_true',help='reboot after verification and wait for q9sh')
    args=ap.parse_args()
    if not args.root.is_dir():
        ap.error('missing distribution directory')
    fd=os.open(args.port,os.O_RDWR|os.O_NONBLOCK|os.O_NOCTTY)
    saved=termios.tcgetattr(fd)
    try:
        tty.setraw(fd)
        attrs=termios.tcgetattr(fd)
        attrs[2]=termios.CLOCAL|termios.CREAD|termios.CS8
        attrs[4]=attrs[5]=termios.B115200
        termios.tcsetattr(fd,termios.TCSAFLUSH,attrs)
        link=Link(fd,fd)
        link.send(b'ver\r')
        if b'Q9-OS q9sh' not in link.wait(b'q9$ ',5):
            raise RuntimeError('Expected Q9 shell')
        # Pin the exact bytes checked here for the subsequent transfer.
        files = list(tree(args.root))
        candidates = [data for name, data in files if name.lower() == 'q9boot']
        if len(candidates) > 1:
            raise SystemExit('Multiple q9boot files in the distribution root')
        candidate = candidates[0] if candidates else None
        if candidate is not None or args.reboot:
            try:
                count = check_boot(link, candidate)
            except ValueError as exc:
                raise SystemExit(f'Update stopped before transfer. {exc}') from exc
            print(f'USB and SATA boot inventories match ({count} modules).')
        sync(link,files)
        if args.reboot:
            reboot(link)
            log = link.wait(b'q9$ ',90)
            if b'Q9-OS/x86 q9sh ready' not in log:
                raise RuntimeError('Did not see q9sh after reboot')
            for line in log.splitlines():
                if line.startswith((b'Q9Boot: ', b'Q9X: USB ')):
                    print(line.decode(errors='replace'))
            if b'Q9Boot: SATA /q9/q9boot' not in log:
                raise SystemExit('SATA boot unconfirmed. Check the recovery boot log above.')
            link.send(b'pwd\r')
            print(link.wait(b'q9$ ',10).decode(errors='replace'))
    finally:
        termios.tcsetattr(fd,termios.TCSANOW,saved)
        os.close(fd)

if __name__=='__main__':
    main()
