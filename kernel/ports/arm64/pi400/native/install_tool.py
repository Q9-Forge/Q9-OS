#!/usr/bin/env python3
"""Install Q9 files through the Pi SCF console; Linux is not required."""
import json
import os
from pathlib import Path
import re
import select
import sys
import time
import zlib
from update_tool import Serial, usb_port, transfer, validate


sys.path.insert(0, str(Path(__file__).resolve().parents[5]/'tools/image'))
from common.sync_protocol import checked_files, send_files
sys.path.insert(0, str(Path(__file__).resolve().parents[5]/'tools/image/common'))
from distribution import manifest
from cursors import cursor_files


class InstallSerial(Serial):
    def read_exact(self, count, timeout=20):
        deadline=time.monotonic()+timeout
        while len(self.buffer)<count:
            wait=deadline-time.monotonic()
            if wait<=0 or not select.select([self.fd],[],[],wait)[0]:
                raise TimeoutError('Q9 install acknowledgement timed out')
            try:
                data=os.read(self.fd,4096)
            except BlockingIOError:
                continue
            if not data:
                raise OSError('Q9 USB disconnected')
            self.buffer.extend(data)
        result=bytes(self.buffer[:count]);del self.buffer[:count]
        return result

    def wait_for(self, marker, timeout=30):
        deadline = time.monotonic()+timeout
        seen = bytearray()
        while not seen.endswith(marker):
            seen.extend(self.read_exact(1, max(0, deadline-time.monotonic())))
            if len(seen)>16384:
                raise ValueError('Unexpected Q9 console data')

    def byte(self, timeout=30):
        return self.read_exact(1, timeout)[0]

    def send(self, frame):
        for at in range(0, len(frame), 120):
            self.write(frame[at:at+120].hex().encode('ascii')+b'\r')
            if self.byte()!=ord('A'):
                raise ValueError('Q9 rejected a transfer block')

    def commit(self):
        self.write(b'COMMIT\r')

    def acknowledge(self, name, percent, timeout=30):
        wanted=f'Receiving {name}: {percent:3d}%'.encode('ascii')
        deadline=time.monotonic()+timeout
        line=bytearray()
        while True:
            byte=self.read_exact(1,max(0,deadline-time.monotonic()))
            if byte in (b'\r',b'\n'):
                if not line:continue
                if bytes(line)==wanted:return
                raise ValueError('Q9 rejected a file block: '+line.decode('ascii',errors='replace'))
            line.extend(byte)
            if len(line)>128:raise ValueError('invalid Q9 block acknowledgement')

    def expect(self, wanted, timeout=30):
        deadline=time.monotonic()+timeout
        line=bytearray()
        while True:
            byte=self.read_exact(1,max(0,deadline-time.monotonic()))
            if byte==b'\n':
                value=bytes(line).rstrip(b'\r');line.clear()
                if value in ((wanted,) if isinstance(wanted,bytes) else wanted):return value
                if isinstance(wanted,bytes) and wanted.startswith(b'Q9INSTALL READY ') and value.startswith(b'Q9INSTALL READY '):
                    raise ValueError('older Q9 receiver: run Enable-Q9-SD-Updates.command through update first')
                if value.startswith(b'Q9INSTALL ERROR') or value==b'Q9UPDATE ERROR':
                    raise ValueError(value.decode()+': installation stopped; inspect Q9 output')
            else:
                line.extend(byte)
                if len(line)>16384:raise ValueError('unexpected USB console data')


def plan(build):
    build=Path(build)
    files=[]
    for folder,index in [('CMDS','commands.json'),('SCRIPTS','scripts.json')]:
        names=json.loads((build/'rootfs'/index).read_text())
        if len(names)!=len(set(names)) or not names:raise ValueError('invalid '+index)
        for name in names:
            if not isinstance(name,str) or not 1<=len(name)<=24 or not all(c.isascii() and (c.isalnum() or c in '_-') for c in name):
                raise ValueError('invalid name in '+index)
            files.append((folder+'/'+name,(build/'rootfs/DD'/folder/name).read_bytes()))
    image = build/'rootfs'
    index = image/'assets.json'
    if index.exists():
        assets = json.loads(index.read_text())
    else:
        # SD builds from before the shared asset index.
        assets = ['SYS/FONTS/'+name for name in json.loads((image/'fonts.json').read_text())]
        assets += ['SYS/CURSORS/'+name for name in cursor_files()] + ['startup']
    for path in assets:
        if path!='startup' and not re.fullmatch(r'SYS/(FONTS/[a-z0-9]{1,23}\.fnt|CURSORS/[a-z0-9]{1,24}\.cur|KEYMAPS/[a-z0-9_-]{1,8})'
                                                r'|AUDIO/[a-z0-9_-]{1,24}\.wav|IMAGES/[a-z0-9_-]{1,24}\.jpg',path):
            raise ValueError('Invalid asset path '+path)
        files.append((path,(image/'DD'/path).read_bytes()))
    boot = [(name,(build/name).read_bytes()) for name in ('q9boot','q9pi400.img')]
    files = list(manifest(files, boot=boot).items())
    for name,data in files:
        if not 0<len(data)<=0x100000:raise ValueError('invalid file size: '+name)
    return files


def bootstrap(link, receiver):
    """One-time v4 bridge, restricted to the new receiver itself."""
    name = 'CMDS/ddsync'
    if not 0 < len(receiver) <= 0x100000 or b'Q9SLOTS Q9SYNC1' not in receiver:
        raise ValueError('Missing ddsync receiver in the Pi build')
    link.write(b'usbinstall\rHELLO\r')
    link.expect(b'Q9INSTALL READY 4')
    link.write(f'FILE {len(receiver):08x} {zlib.crc32(receiver):08x} {name}\r'.encode())
    if link.expect((b'Q9INSTALL SEND',b'Q9INSTALL SAME')) == b'Q9INSTALL SEND':
        for at in range(0,len(receiver),120):
            block = receiver[at:at+120]
            link.write(block.hex().encode()+b'\r')
            link.acknowledge(name,(at+len(block))*100//len(receiver))
        link.expect(b'Q9INSTALL VERIFIED',120)
        link.commit()
        link.expect(b'Q9INSTALL INSTALLED',60)
    link.write(b'DONE\r')
    link.expect(b'Q9INSTALL DONE')
    link.wait_for(b'q9$ ')


def install(link, files, boot_packet=None, progress=print, *, start=True):
    if boot_packet is not None:
        validate(boot_packet)
    files = checked_files(files)
    # Queue HELLO with the command for the polled USB console.
    link.write(b'ddsync\rHELLO\r' if start else b'HELLO\r')
    link.wait_for(b'Q9SLOTS Q9SYNC1H')
    def report(state, name, sent):
        progress(f'Installed {name}' if state=='W' else f'Unchanged: {name}')
    _, changed = send_files(link, files, report, progress)
    boot = changed and boot_packet is not None
    link.write(b'BOOT\r' if boot else b'DONE\r')
    if link.byte()!=ord('K'):
        raise ValueError('Missing SD completion')
    if boot:
        link.write(b'GO\r')
        transfer(link, boot_packet)
    return changed


def console_progress(message):
    # Refresh one terminal line for upload progress; logs retain separate lines.
    if sys.stdout.isatty():
        print('\r\033[K'+message,end='' if message.startswith('Uploading ') else '\n',flush=True)
    else:print(message,flush=True)


def configure(parser):
    parser.add_argument('--bootstrap', action='store_true',
                        help='upgrade a Pi running usbinstall v4 before synchronization')
    parser.add_argument('build',type=Path)
    parser.add_argument('--port')
    parser.add_argument('--no-boot',action='store_true',help='install files and return to the current Q9 shell')


def run(args):
    files=plan(args.build)
    packet=None if args.no_boot else (args.build/'q9pi400.q9u').read_bytes()
    if packet is not None:validate(packet)
    port=args.port or usb_port()
    print(f'Using {port}. Starting ddsync on the Q9 serial shell.',flush=True)
    link=InstallSerial(port)
    try:
        if args.bootstrap:
            bootstrap(link, dict(files)['CMDS/ddsync'])
        changed=install(link,files,packet,console_progress)
    finally:link.close()
    print(f'{changed} file(s) installed; remaining files unchanged.'+(' Q9 is restarting from SD.' if packet and changed else ''))

# Older launchers use this path directly. Keep argument handling in ddsync.
if __name__ == '__main__':
    from ddsync import main
    sys.argv.insert(1, 'pi400')
    main()
