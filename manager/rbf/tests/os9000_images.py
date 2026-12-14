"""Construct test volumes without Q9-Tools. No third-party media is required."""
import functools
import operator
import pathlib
import struct
import subprocess
import sys


def image(path, order, root):
    # The high-LBN fixture is sparse. Force the bitmap away from both FDs.
    blocks = root + 4096
    maps = (blocks + 4095) // 4096
    bitmap = bytearray(maps * 512)

    def mark(lbn):
        bitmap[lbn // 8] |= 0x80 >> (lbn % 8)

    def put(lbn, data):
        disk.seek(lbn * 512)
        disk.write(data)
        for i in range((len(data) + 511) // 512):
            mark(lbn + i)

    def descriptor(lbn, flags, links, size, first, count):
        fd = bytearray(512)
        struct.pack_into(order + 'III4HI', fd, 0, 0xfdb0b0fd, 0, flags, 0, 0, 0, links, size)
        struct.pack_into(order + 'H', fd, 44, 1)
        struct.pack_into(order + 'II', fd, 48, first, count)
        struct.pack_into(order + 'II', fd, 504, lbn, lbn)
        parity = functools.reduce(operator.xor, struct.unpack(order + '128I', fd), 0xffffffff)
        struct.pack_into(order + 'I', fd, 4, parity)
        put(lbn, fd)

    payload = bytes(range(256)) * 4
    with path.open('xb') as disk:
        disk.truncate(blocks * 512)
        ident = bytearray(512)
        struct.pack_into(order + 'III', ident, 0, 0xadb0b0ad, 123, blocks)
        struct.pack_into(order + 'HHHHIIII', ident, 20, 512, 0x8000, 1, 0, 1, 0, 0, root)
        ident[88] = ord('B' if order == '>' else 'L')
        put(0, ident)
        descriptor(1, 3, 1, len(bitmap), 8, maps)
        descriptor(root, 0x8777, 3, 192, root + 1, 1)
        entries = [(b'..', root), (b'.', root), (b'example', root + 2)]
        put(root + 1, b''.join(struct.pack(order + '60sI', *entry) for entry in entries))
        descriptor(root + 2, 0x777, 1, len(payload), root + 3, 2)
        put(root + 3, payload)
        for lbn in range(8, 8 + maps):
            mark(lbn)
        for lbn in range(blocks, maps * 4096):
            mark(lbn)
        put(8, bitmap)
    return payload


def main(tmp):
    for order, name in [('<', 'le'), ('>', 'be')]:
        disk = tmp / (name + '-high.img')
        ref = tmp / (name + '.bin')
        ref.write_bytes(image(disk, order, 0x1000010))
        subprocess.run([tmp / 'image-test', disk, '0', '/dd/example', ref], check=True)
        disk.unlink()
    image(tmp / 'big-endian.img', '>', 32)


if __name__ == '__main__':
    main(pathlib.Path(sys.argv[1]))
