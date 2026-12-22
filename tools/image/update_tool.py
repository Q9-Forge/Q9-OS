#!/usr/bin/env python3
"""Package/send a native Pi 400 or Pi Zero RAM update over USB CDC or the Zero development UART (no dependencies)."""
import argparse
import fcntl
import glob
import hashlib
import os
from pathlib import Path
import re
import select
import struct
import subprocess
import sys
import termios
import time
import tty
import zlib

HEADER = struct.Struct('<8s6I')
LIMIT = 0x100000
DEST = 0x80000
# Load address, maximum payload and first ARM instruction.
TARGETS = {
    400: (DEST, LIMIT, 0xd5034fdf),
    0: (0x8000, 0xf0000 - 0x8000, 0xf10e00df),
}


def validate(packet):
    if len(packet) < HEADER.size:
        raise ValueError('truncated update header')
    magic, version, board, size, crc, load, entry = HEADER.unpack_from(packet)
    image = packet[HEADER.size:]
    if board not in TARGETS:
        raise ValueError('unknown update target')
    dest, limit, first = TARGETS[board]
    if (magic, version, load, entry) != (b'Q9PIUPD1', 1, dest, dest):
        raise ValueError('not a supported Q9 Pi RAM update')
    if not 64 <= size <= limit or len(image) != size:
        raise ValueError('image size mismatch or image exceeds reserved staging space')
    if image[:4] != struct.pack('<I', first) or zlib.crc32(image) != crc:
        raise ValueError('image entry or checksum is invalid')
    return image


def package(image, board=400):
    dest = TARGETS[board][0]
    packet = HEADER.pack(b'Q9PIUPD1', 1, board, len(image), zlib.crc32(image), dest, dest) + image
    validate(packet)
    return packet


def ports_from_ioreg(data, board=400):
    # ioreg includes matching devices nested beneath matching USB hubs. Track
    # tree ancestry rather than assuming each device is an unindented root.
    roots, stack = [], []
    for line in data.splitlines():
        match = re.match(r'^([ |]*)\+-o .*?<class ([^,>]+)', line)
        if match:
            depth = len(match[1])
            while stack and stack[-1][0] >= depth:
                stack.pop()
            node = {'class': match[2], 'children': []}
            (stack[-1][1]['children'] if stack else roots).append(node)
            stack.append((depth, node))
        elif stack:
            prop = re.search(r'"(idVendor|idProduct)" = (\d+)', line)
            port = re.search(r'"IOCalloutDevice" = "([^"\n]+)"', line)
            serial = re.search(r'"USB Serial Number" = "([^"]+)"', line)
            if serial:
                stack[-1][1]['serial'] = serial[1]
            if prop:
                stack[-1][1][prop[1]] = int(prop[2])
            if port:
                stack[-1][1]['port'] = port[1]
    ports = set()
    def walk(node, q9=False):
        if node['class'] == 'IOUSBHostDevice':
            q9 = (node.get('idVendor'), node.get('idProduct')) == (0xcafe, 0x4009)
            if board == 0:
                q9 = q9 and node.get('serial') == 'Q9ZERO'
            else:
                q9 = q9 and node.get('serial') != 'Q9ZERO'
        if q9 and node.get('port'):
            ports.add(node['port'])
        for child in node['children']:
            walk(child, q9)
    for root in roots:
        walk(root)
    return ports


def usb_port(board=400):
    """Select only Q9's VID/PID; unrelated USB modems must never receive images."""
    if sys.platform != 'darwin':
        raise ValueError('specify --port for the Q9 USB CDC device')
    # Text output avoids ioreg's archive mode, which requires a temporary file.
    data = subprocess.check_output(['ioreg', '-r', '-c', 'IOUSBHostDevice', '-l', '-w', '0'],
                                   text=True, timeout=10)
    ports = ports_from_ioreg(data, board)
    if len(ports) != 1:
        visible = ', '.join(glob.glob('/dev/cu.usbmodem*')) or 'none'
        raise ValueError(f'found {len(ports)} Q9 CDC ports; visible USB modems: {visible}. '
                         'Use --port only for the verified Q9 device.')
    return ports.pop()


class Serial:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        self.saved = None
        self.buffer = bytearray()
        try:
            fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            self.saved = termios.tcgetattr(self.fd)
            tty.setraw(self.fd, termios.TCSANOW)
            settings = termios.tcgetattr(self.fd)
            settings[4] = settings[5] = termios.B115200
            settings[2] |= termios.CLOCAL | termios.CREAD
            termios.tcsetattr(self.fd, termios.TCSANOW, settings)
            fcntl.ioctl(self.fd, termios.TIOCMBIS, struct.pack('I', termios.TIOCM_DTR))
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.saved is not None:
            try:
                termios.tcsetattr(self.fd, termios.TCSANOW, self.saved)
            except OSError:
                pass  # A successful RAM boot disconnects this USB device.
        os.close(self.fd)

    def write(self, data):
        end = time.monotonic() + 10
        view = memoryview(data)
        while view:
            wait = end - time.monotonic()
            if wait <= 0 or not select.select([], [self.fd], [], wait)[1]:
                raise TimeoutError('Q9 USB write timed out')
            try:
                n = os.write(self.fd, view)
                if not n:
                    raise OSError('Q9 USB disconnected')
                view = view[n:]
            except BlockingIOError:
                continue

    def expect(self, wanted, timeout=15):
        end = time.monotonic() + timeout
        while True:
            while b'\n' in self.buffer:
                line, _, remainder = self.buffer.partition(b'\n')
                self.buffer = bytearray(remainder)
                line = bytes(line).rstrip(b'\r')
                if line == wanted:
                    return
                if line == b'Q9UPDATE ERROR':
                    raise ValueError('Q9 rejected or cancelled the update; old image retained')
            wait = end - time.monotonic()
            if wait <= 0 or not select.select([self.fd], [], [], wait)[0]:
                raise TimeoutError(f'timed out waiting for {wanted.decode()}')
            try:
                chunk = os.read(self.fd, 4096)
            except BlockingIOError:
                continue
            if not chunk:
                raise OSError('Q9 USB disconnected')
            self.buffer.extend(chunk)
            if len(self.buffer) > 16384:
                raise ValueError('unexpected serial data; check the selected USB device')


def send_blocks(link, image):
    link.expect(b'Q9UPDATE SEND')
    for at in range(0, len(image), 4096):
        link.write(image[at:at+4096])
        link.expect(b'Q9UPDATE NEXT')


def wifi_files(directory):
    # Fixed allowlist. No device-supplied pathname is opened on the host.
    files = []
    for suffix, digest in (
        ('bin', 'dc4429f13b59f8c271e940c28b2a197455a8e02270fcc7a2f9036aa1e4c739fb'),
        ('txt', '44e0bb322dc1f39a4b0a89f30ffdd28bc93f7d7aaf534d06d229fe56f6198194'),
        ('clm_blob', '2dbd7d22fc9af0eb560ceab45b19646d211bc7b34a1dd00c6bfac5dd6ba25e8a'),
    ):
        name = 'brcmfmac43456-sdio.' + suffix
        image = (directory / name).read_bytes()
        if hashlib.sha256(image).hexdigest() != digest:
            raise ValueError('unexpected firmware file ' + name)
        files.append((name, image))
    return files


def wifi_trial(link, directory):
    for name, image in wifi_files(directory):
        link.expect(b'Q9WIFI SYS/WIFI/' + name.encode(), 60)
        link.write(struct.pack('<I', len(image)))
        send_blocks(link, image)
    link.expect(b'Q9WIFI COMPLETE', 30)


def transfer(link, packet):
    image = validate(packet)
    link.expect(b'Q9UPDATE READY 1', 60)
    link.write(packet[:HEADER.size])
    send_blocks(link, image)
    link.expect(b'Q9UPDATE VERIFIED')
    link.write(b'BOOT\n')
    link.expect(b'Q9UPDATE BOOTING')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    pack = sub.add_parser('pack')
    pack.add_argument('--board', type=int, choices=TARGETS, default=400,
                      help='0 for Pi Zero, 400 for Pi 400 (default)')
    pack.add_argument('image', type=Path)
    pack.add_argument('output', type=Path)
    send = sub.add_parser('send')
    send.add_argument('packet', type=Path)
    send.add_argument('--port')
    mode = send.add_mutually_exclusive_group()
    mode.add_argument('--hub-boot', action='store_true',
                      help='use the Zero USB host serial update window on an explicit Mac port')
    mode.add_argument('--uart-boot', action='store_true',
                      help='wait for the Pi Zero development boot window on an explicit UART')
    wifi = sub.add_parser('wifi-trial', help='serve Pi 400 radio files in RAM only')
    wifi.add_argument('directory', type=Path)
    args = parser.parse_args()
    if args.command == 'wifi-trial':
        link = Serial(usb_port(400))
        try:
            print('Run wifiprobe at the Pi 400 prompt.', flush=True)
            wifi_trial(link, args.directory)
        finally:
            link.close()
        print('Pi 400 radio firmware and passive scan passed.')
        return
    if args.command == 'pack':
        args.output.write_bytes(package(args.image.read_bytes(), args.board))
        print(f'Packaged {args.output}')
        return
    packet = args.packet.read_bytes()
    validate(packet)
    board = HEADER.unpack_from(packet)[2]
    port = args.port
    if (args.uart_boot or args.hub_boot) and (not port or board != 0):
        parser.error('serial boot needs a Zero packet and --port')
    if port is None:
        print('Waiting up to 10 seconds for the Q9 USB device...', flush=True)
        deadline = time.monotonic() + 10
        while True:
            try:
                port = usb_port(board)
                break
            except ValueError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.5)
    print(f'Using {port}', flush=True)
    if board == 400:
        print('Run update at the Q9 prompt. Escape on the Pi cancels.', flush=True)
    link = Serial(port)
    try:
        if board == 0:
            if args.hub_boot:
                link.expect(b'Q9 Pi Zero USB serial update window', 120)
            elif args.uart_boot:
                link.expect(b'Q9 Pi Zero UART update window', 120)
            else:
                link.expect(b'Q9-OS/ARM32 Pi Zero | kernel test PASS', 5)
            link.write(b'update\r')
        transfer(link, packet)
    finally:
        link.close()
    print('Q9 verified the image and began the RAM boot.')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, TimeoutError, subprocess.SubprocessError) as exc:
        sys.exit(f'Update failed: {exc}')
