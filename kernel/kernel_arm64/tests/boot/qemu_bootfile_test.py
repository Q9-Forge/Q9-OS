#!/usr/bin/env python3
"""Verify QEMU's actual raw bootfile segment and kernel CRC rejection."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
out = root / 'build/qemu-bootfile-test'
subprocess.run(['sh', str(root / 'build.sh'), str(out)], check=True,
               env={**os.environ, 'Q9A_BOARD': 'virt', 'Q9A_BOOT_SOURCE': 'memory',
                    'Q9A_VARIANT': 'test'})
elf = (out / 'q9boot.elf').read_bytes()
stream = (out / 'q9boot').read_bytes()
phoff = struct.unpack_from('<Q', elf, 32)[0]
phsize, phcount = struct.unpack_from('<HH', elf, 54)
location = None
for index in range(phcount):
    p = phoff + index * phsize
    kind = struct.unpack_from('<I', elf, p)[0]
    offset, address = struct.unpack_from('<QQ', elf, p + 8)
    size = struct.unpack_from('<Q', elf, p + 32)[0]
    if kind == 1 and address <= 0x40800000 < address + size:
        location = offset + 0x40800000 - address
assert location is not None, 'raw bootfile must have a loadable ELF segment'
assert elf[location:location + len(stream)] == stream
kernel_size = struct.unpack_from('<I', stream, 4)[0]
assert struct.unpack_from('<I', stream, 0x24)[0] == 0x800
qemu = shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
with tempfile.TemporaryDirectory(prefix='q9-bootfile-') as temp:
    for name, damage in [('valid', None), ('kernel-crc', 100),
                         ('startup-crc', kernel_size + 100),
                         ('invalid-size', kernel_size + 4)]:
        image = bytearray(elf)
        if damage is not None:
            image[location + damage] ^= 1
        path = Path(temp) / (name + '.elf')
        path.write_bytes(image)
        result = subprocess.run([qemu, '-machine', 'virt,gic-version=2', '-accel', 'tcg',
            '-cpu', 'cortex-a72', '-m', '128M', '-kernel', str(path), '-display', 'none',
            '-monitor', 'none', '-serial', 'stdio', '-no-reboot',
            '-semihosting-config', 'enable=on,target=native'],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=15)
        marker = b'BOOTSTRAP PASS' if damage is None else b'invalid boot module stream'
        assert marker in result.stdout, (name, result.stdout)
        assert result.returncode == (0 if damage is None else 1), (name, result.returncode)
        print(name + ': passed')
print('QEMU raw q9boot handoff and corrupt-module rejection passed.')
