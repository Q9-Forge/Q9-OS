"""Boot the USB image with two noncontiguous, disposable SATA disks."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
from test_usb import exchange

with tempfile.TemporaryDirectory() as folder:
    args = ['qemu-system-i386', '-machine', 'pc', '-m', '128', '-usb',
            '-drive', f'if=none,id=u,format=raw,readonly=on,file={sys.argv[1]}',
            '-device', 'usb-storage,drive=u,bootindex=1',
            '-device', 'ich9-ahci,id=sata', '-display', 'none', '-monitor', 'none',
            '-serial', 'stdio']
    original = {}
    for port in (0, 3):
        path = Path(folder) / f'sata{port}.raw'
        data = bytearray(8 << 20)
        data[510:512] = b'\x55\xaa'
        struct.pack_into('<B3xII', data, 450, 0x83 if not port else 0xee, 2048, 8192)
        if port:
            table = bytearray(16384)
            struct.pack_into('<I28xQQ', table, 0, 0x0fc63daf, 2048, 10239)
            table[56:60] = 'Q9'.encode('utf-16le')
            for lba, other, start in ((1, 16383, 2), (16383, 1, 16351)):
                header = bytearray(92)
                struct.pack_into('<8sIIIIQQQQ16sQIII', header, 0, b'EFI PART', 65536, 92,
                                 0, 0, lba, other, 34, 16350, bytes(16), start, 128, 128,
                                 zlib.crc32(table))
                struct.pack_into('<I', header, 16, zlib.crc32(header))
                data[lba*512:lba*512+92] = header
                data[start*512:start*512+len(table)] = table
        path.write_bytes(data)
        original[path] = data
        args += ['-drive', f'file={path},if=none,format=raw,id=d{port}',
                 '-device', f'ide-hd,drive=d{port},bus=sata.{port},model=TEST{port}']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            exchange(vm)
            for cmd in ('diskinfo', 'echo denied >/hd0', 'diskinfo'):
                reply = exchange(vm, cmd)
                print(reply)
                if cmd == 'diskinfo':
                    assert b'/hd0 TEST0' in reply and b'/hd3 TEST3' in reply
                    assert b'start 2048 count 8192' in reply and b'start 2048 end 10239 Q9 4 MiB' in reply
                else:
                    assert b'203' in reply
        finally:
            vm.kill()
    for path, data in original.items():
        assert path.read_bytes() == data
