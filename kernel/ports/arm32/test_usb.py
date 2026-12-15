"""Check the Q9 Zero CDC monitor on macOS without touching other serial devices."""
import argparse
import os
from pathlib import Path
import re
import select
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools/image'))
from update_tool import Serial, usb_port


def prompt(fd):
    data = bytearray()
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        if select.select([fd], [], [], 0.1)[0]:
            part = os.read(fd, 1024)
            if not part:
                break
            data.extend(part)
            if data.endswith(b'zero> '):
                print(data.decode('ascii', errors='replace'), end='', flush=True)
                return bytes(data)
    raise SystemExit(f'No monitor prompt. Received {data!r}')


def check(fd):
    prompt(fd)
    os.write(fd, b'echo Q9-link-test\r')
    if b'\r\nQ9-link-test\r\n' not in prompt(fd):
        raise SystemExit('Unexpected echo')
    ticks = []
    for _ in range(2):
        os.write(fd, b'status\r')
        result = re.search(rb'ticks (\d+) at (\d+) Hz, .*USB open', prompt(fd))
        if not result:
            raise SystemExit('Invalid USB status')
        ticks.append(int(result[1]))
        time.sleep(0.25)
    if ticks[0] == ticks[1]:
        raise SystemExit('Timer stopped')
    print('USB serial and timer passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--windows', action='store_true', help='exercise the HDMI demo procedures')
    parser.add_argument('--sd', action='store_true', help='read and checksum the SD image twice')
    args = parser.parse_args()
    port = usb_port(0)
    print(port)
    link = Serial(port)
    try:
        check(link.fd)
        if args.sd:
            checks = []
            for _ in range(2):
                link.write(b'sdinfo\r')
                reply = prompt(link.fd)
                match = re.search(rb'FAT32 /q9zero[.]img (\d+) bytes CRC32 ([a-fA-F0-9]{8})', reply)
                if not match or b'sector 0 read twice, matching MBR' not in reply:
                    raise SystemExit('SD boot image read failed')
                checks.append(match.groups())
            if checks[0] != checks[1]:
                raise SystemExit('SD image reads differ')
            print('PASS repeatable FAT32 boot image reads')
        if args.windows:
            from test_windows import check_windows
            def command(line):
                link.write(line + b'\r')
                return prompt(link.fd)
            check_windows(command)
    finally:
        link.close()
