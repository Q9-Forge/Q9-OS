"""Boot twice and check a disposable 16 GiB Q9 slice and its neighbors."""
import struct
import subprocess
import sys
import tempfile
import uuid
import zlib
from pathlib import Path
from test_usb import exchange

Q9 = uuid.UUID('a70b04be-9cb2-59ef-80f6-1b485bdc6163')
GUID = uuid.UUID('3859286c-8a90-4d98-8793-e933732dd2e4')
START = 16384
COUNT = 33554432
END = START + COUNT
SIZE = END + 2048

def prepare(path, failure=None):
    with path.open('wb') as disk:
        disk.truncate(SIZE*512)
        mbr = bytearray(512)
        struct.pack_into('<B3xII', mbr, 450, 0xee, 1, SIZE-1)
        mbr[510:] = b'\x55\xaa'
        disk.write(mbr)
        table = bytearray(16384)
        def entry(idx, kind, ident, start, end, name):
            struct.pack_into('<16s16sQQQ72s', table, 128*idx, kind.bytes_le, ident.bytes_le,
                             start, end, 0, name.encode('utf-16le'))
        entry(0, uuid.uuid4(), uuid.uuid4(), 2048, START if failure=='overlap' else START-1, 'other')
        entry(2, Q9 if failure!='type' else uuid.uuid4(), GUID, START, END-1, 'Q9')
        if failure=='duplicate':
            entry(1,Q9,uuid.uuid4(),END,END+99,'Q9')
        for lba, other, first in ((1,SIZE-1,2),(SIZE-1,1,SIZE-33)):
            h = bytearray(92)
            struct.pack_into('<8sIIIIQQQQ16sQIII', h, 0, b'EFI PART', 65536, 92,
                             0,0,lba,other,2048,SIZE-34,bytes(range(16)),first,128,128,
                             zlib.crc32(table))
            struct.pack_into('<I',h,16,zlib.crc32(h))
            disk.seek(lba*512)
            disk.write(h)
            disk.seek(first*512)
            disk.write(table)
        if failure=='backup':
            disk.seek((SIZE-33)*512)
            disk.write(b'corrupt')
        disk.seek((START-1)*512)
        disk.write(b'A'*512)
        disk.seek(END*512)
        disk.write(b'B'*512)

def outside(path):
    with path.open('rb') as f:
        left=f.read(START*512)
        f.seek(END*512)
        return left,f.read()

def machine(path, image, *options, xhci=False):
    args=['qemu-system-i386','-machine','pc','-m','128',*(['-device','qemu-xhci,id=xhci'] if xhci else ['-usb']),
          '-drive',f'if=none,id=u,format=raw,readonly=on,file={image}',
          '-device','usb-storage,drive=u,bootindex=1',
          '-device','ich9-ahci,id=sata','-display','none','-monitor','none','-serial','stdio',
          '-drive',f'file={path},if=none,format=raw,id=d',
          '-device','ide-hd,drive=d,bus=sata.0']
    return subprocess.Popen([*args,*options],stdin=subprocess.PIPE,stdout=subprocess.PIPE)

def boot(path, commands):
    with machine(path, sys.argv[1]) as vm:
        try:
            exchange(vm)
            for cmd, marker in commands:
                print(cmd,flush=True)
                reply=exchange(vm,cmd)
                print(reply,flush=True)
                assert marker in reply,reply
        finally:
            vm.kill()

if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        path=Path(tmp)/'disk.raw'
        prepare(path)
        before=outside(path)
        fmt='q9format '+str(GUID)
        boot(path,[('diskinfo',b'Q9 16384 MiB'),('q9format',str(GUID).encode()),
                   ('q9format '+str(uuid.uuid4()),b'refused'),(fmt,b'FAT32 mounted on /h0'),
                   ('dir /h0',b'Directory'),('makdir /h0/demo',b'q9$ '),
                   ('echo persistent >/h0/demo/proof',b'q9$ '),('list /h0/demo/proof',b'persistent'),
                   ('dir /h0/demo',b'proof'),('echo unsafe >/hd0',b'203')])
        assert before==outside(path)
        boot(path,[(fmt,b'refused'),('chd /h0/demo',b'q9$ '),('list proof',b'persistent'),
                   ('diskinfo',b'Q9 16384 MiB'),('list proof',b'persistent'),
                   ('pwd',b'/h0/demo'),('chd /dd',b'q9$ '),('pwd',b'/r0'),
                   ('del /h0/demo/proof',b'q9$ '),
                   ('deldir /h0/demo\rd',b'Removed directory')])
        assert before==outside(path)
        with path.open('rb') as f:
            f.seek(START*512)
            b=f.read(512)
            assert b[82:90]==b'FAT32   ' and b[16]==2 and struct.unpack_from('<I',b,32)[0]==COUNT
            reserved=struct.unpack_from('<H',b,14)[0]
            size=struct.unpack_from('<I',b,36)[0]
            f.seek((START+reserved)*512)
            assert f.read(size*512)==f.read(size*512)
        for fault in ('overlap','duplicate','type','backup'):
            prepare(path,fault)
            before=outside(path)
            boot(path,[(fmt,b'249')])
            assert before==outside(path)
            with path.open('rb') as f:
                f.seek(START*512)
                assert f.read(512)==bytes(512)
        print('PASS: FAT32, persistence, raw denial, GPT guards and unchanged neighbors')
