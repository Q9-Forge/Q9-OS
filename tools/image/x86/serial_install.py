#!/usr/bin/env python3
"""Update the Q9 x86 USB payload through COM1 during a legacy BIOS boot."""
import argparse
import os
from pathlib import Path
import select
import struct
import termios
import time
import zlib

BLOCK = 16384
HELLO = b'Q9USB1?\r\n'


def validate(image):
    header = image[16384:17408]
    if len(image) != 8388608 or zlib.crc32(header[:1020]) != int.from_bytes(header[1020:], 'little'):
        raise ValueError('invalid Q9 USB manifest')
    magic, generation, entry, size = struct.unpack_from('<4sIII', header)
    if (magic != b'Q9U1' or generation != 1 or not 0x200000 <= entry < 0x210000
            or not 0x210000 < size <= BLOCK * 240):
        raise ValueError('expected a freshly built Q9 USB image')
    blocks = []
    for index in range((size + BLOCK - 1) // BLOCK):
        offset = 32768 + index * BLOCK
        block = image[offset:offset + BLOCK]
        if zlib.crc32(block) != struct.unpack_from('<I', header, 16 + 4 * index)[0]:
            raise ValueError(f'bad source block {index}')
        blocks.append(block)
    return header, blocks


class Link:
    def __init__(self, reader, writer):
        self.reader, self.writer = reader, writer
        self.buffer = bytearray()

    def send(self, data):
        while data:
            if not select.select([], [self.writer], [], 5)[1]:
                raise TimeoutError('COM1 write stalled')
            count = os.write(self.writer, data)
            if not count:
                raise EOFError('serial connection closed')
            data = data[count:]

    def byte(self, timeout=45):
        if not self.buffer:
            if timeout <= 0 or not select.select([self.reader], [], [], timeout)[0]:
                raise TimeoutError('no response from Q9')
            self.buffer.extend(os.read(self.reader, 4096))
            if not self.buffer:
                raise EOFError('serial connection closed')
        return self.buffer.pop(0)

    def wait(self, marker, timeout):
        end = time.monotonic() + timeout
        buf = bytearray()
        while not buf.endswith(marker):
            buf.append(self.byte(end - time.monotonic()))
            if len(buf) > 4096:
                del buf[:2048]
        return bytes(buf)


def install(link, image, timeout=180, progress=print):
    header, blocks = validate(image)
    progress('Waiting for Q9 USB boot on COM1...')
    link.wait(HELLO, timeout)
    link.send(b'Q9UP')
    if link.byte() != ord('M'):
        raise RuntimeError('manifest request missing')
    link.send(header)
    sent = 0
    while True:
        reply = link.byte()
        if reply == ord('K'):
            break
        if reply != ord('B'):
            raise RuntimeError(f'update failed, device response {reply:02x}')
        index = link.byte()
        if index >= len(blocks) or sent >= 3 * len(blocks):
            raise RuntimeError('unexpected block request')
        progress(f'Sending block {index + 1}/{len(blocks)}')
        link.send(blocks[index])
        sent += 1
    progress(f'Verified on target, {sent} blocks sent ({sent * BLOCK} bytes).')
    boot = link.wait(b'q9$ ', 30)
    if b'Q9-OS/x86 q9sh ready' not in boot:
        raise RuntimeError('missing Q9 shell banner')
    for line in boot.splitlines():
        if line.startswith((b'Q9X: storage PCI ', b'Q9X: USB ', b'Q9Boot: ')):
            progress(line.decode('ascii', errors='replace'))
    progress('COM1 shell ready.')
    return sent


def reboot(link):
    """Verify a responsive Q9 shell before requesting a hardware reset."""
    link.send(b'ver\r')
    if b'Q9-OS q9sh (shared shell)' not in link.wait(b'q9$ ', 5):
        raise RuntimeError('expected an idle Q9 shell on COM1')
    link.send(b'reboot\r')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--port', required=True)
    parser.add_argument('--reboot', action='store_true',
                        help='restart a running Q9 PC before installing (discards RAM disk changes)')
    parser.add_argument('--timeout', type=int, default=180)
    args = parser.parse_args()
    image = args.image.read_bytes()
    validate(image)
    fd = os.open(args.port, os.O_RDWR | os.O_NONBLOCK | os.O_NOCTTY)
    old = termios.tcgetattr(fd)
    try:
        attrs = termios.tcgetattr(fd)
        attrs[:3] = [0, 0, termios.CLOCAL | termios.CREAD | termios.CS8]
        attrs[3:6] = [0, termios.B115200, termios.B115200]
        attrs[6][termios.VMIN] = 1
        attrs[6][termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSAFLUSH, attrs)
        link = Link(fd, fd)
        if args.reboot:
            reboot(link)
        install(link, image, args.timeout)
    finally:
        termios.tcsetattr(fd, termios.TCSANOW, old)
        os.close(fd)


if __name__ == '__main__':
    main()
