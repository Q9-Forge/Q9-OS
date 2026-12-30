"""Package the Q9 x86 BIOS loader, RAM disk and boot modules into a USB image."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import zlib


def bootstrap(out, internal=False, *, high_ram=False):
    source = Path(__file__).with_name('bios_usb.S')
    obj = out / 'bios_usb.o'
    helpers = []
    bios = out / 'bios_usb.bin'
    cc = [os.getenv('Q9X_CC', 'clang'), '--target=i386-unknown-none-elf', '-march=i386']
    if high_ram:
        cc += ['-DQ9_PC_MAP_LIMIT=0x1000000000ULL', '-DQ9_PC_WIDESCREEN']
    if internal:
        cc.append('-DQ9_INTERNAL')
    subprocess.run(cc + ['-c', source, '-o', obj], check=True)
    for name in ('serial_boot', 'e820', 'vbe'):
        helper = out / ('bios_' + name + '.o')
        subprocess.run(cc + ['-m16', '-Oz', '-ffreestanding', '-fno-pic', '-fno-stack-protector',
                             '-Wall', '-Wextra', '-Werror', '-c', source.with_name(name + '.c'),
                             '-o', helper], check=True)
        helpers.append(helper)
    subprocess.run([os.getenv('Q9X_LD', 'ld.lld'), '-m', 'elf_i386', '--oformat=binary',
                    '--image-base=0', '-Ttext=0x7c00', '-o', bios, obj, *helpers], check=True)
    code = bios.read_bytes()
    if len(code) > 16384 or code[510:512] != b'\x55\xaa':
        raise ValueError('Invalid BIOS bootstrap')
    return code


def pack(out):
    elf = (out / 'q9boot.elf').read_bytes()
    entry, phoff = struct.unpack_from('<II', elf, 24)
    stride, count = struct.unpack_from('<HH', elf, 42)
    loader = bytearray(65536)
    for i in range(count):
        kind, offset, _, address, size, span = struct.unpack_from('<6I', elf, phoff + i * stride)
        if kind != 1:
            continue
        start = address - 0x200000
        if start < 0 or start + span > len(loader) or size > span or offset + size > len(elf):
            raise ValueError('Q9Boot ELF segment outside loader reservation')
        loader[start:start + size] = elf[offset:offset + size]
    disk = (out / 'disk.img').read_bytes()
    boot = (out / 'q9boot').read_bytes()
    if len(disk) != 2 * 1024 * 1024 or not 0x200000 <= entry < 0x210000:
        raise ValueError('Invalid RAM disk size or loader entry')
    if (out / "cfg/rbram").read_bytes() not in boot or (out / 'rbata/rbata').read_bytes() in boot:
        raise ValueError('Expected RAM disk bootfile without ATA driver')
    payload = loader + disk + boot
    pack_banks(out, entry, payload, video=os.getenv("Q9X_VGA_TEXT") != "1")


def pack_banks(out, entry, payload, *, video=False, high_ram=False):
    if len(payload) > 240 * 16384:
        raise ValueError('USB payload exceeds slot capacity')
    header = bytearray(1024)
    struct.pack_into('<4sIII', header, 0, b'Q9U1', 1, entry, len(payload))
    if video:
        header[976:980] = b"QFB1"  # request VBE only for framebuffer-aware banks
    payload.extend(bytes(-len(payload) % 16384))
    for i in range(0, len(payload), 16384):
        struct.pack_into('<I', header, 16 + i // 4096, zlib.crc32(payload[i:i + 16384]))
    struct.pack_into('<I', header, 1020, zlib.crc32(header[:1020]))
    code = bootstrap(out, high_ram=high_ram)
    image = bytearray(8 * 1024 * 1024)
    image[:len(code)] = code
    image[16384:17408] = header
    image[20480:21504] = header
    for offset in (32768, 4194304):
        image[offset:offset + len(payload)] = payload
    target = out / 'q9-usb.img'
    target.write_bytes(image)
    print('USB boot image:', target)


if __name__ == '__main__':
    pack(Path(sys.argv[1]))
