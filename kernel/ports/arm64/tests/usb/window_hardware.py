"""Exercise an installed Q9 system via its idle /t0 shell. Replaces HDMI contents."""
import argparse
import os
from pathlib import Path
import re
import select
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'pi400/native'))
from install_tool import InstallSerial


def command(port, line, expected=None, *, exhaustion=False):
    port.write(line.encode('ascii') + b'\r')
    deadline = time.monotonic() + 12
    data = bytearray()
    while not data.endswith(b'q9$ '):
        left = deadline - time.monotonic()
        if left <= 0 or not select.select([port.fd], [], [], left)[0]:
            raise TimeoutError((line, data))
        chunk = os.read(port.fd, 4096)
        if not chunk:
            raise EOFError(line)
        data.extend(chunk)
    reply = data.decode('ascii', errors='replace')
    errors = re.findall(r'error #?[0-9]+:([0-9]+)', reply, flags=re.I)
    if errors != (['221'] if exhaustion else []) or (expected and not re.search(expected, reply)):
        raise RuntimeError((line, reply))
    return reply


def usage(port):
    return re.search(r'(\d+) used, (\d+) buffers', command(port, 'gplist', r'\d+ used, \d+ buffers')).groups()


def test(port, repeats, pause):
    initial = usage(port)
    command(port, 'mdir >/w4')
    command(port, 'window /w1 size', '80 x 24')
    for line in ('iniz /w4', 'iniz w4', 'deiniz /w4', 'mdir >/w4', 'deiniz w4'):
        command(port, line)
    command(port, 'window /w1 size', '80 x 24')
    command(port, 'window /w1 mosaic')
    for unit in range(2,25):
        command(port, f'echo Testing window {unit} >/w')
        command(port, 'sleep -s 10 <>>>/w &', r'\+\d+')
    command(port, 'echo Unexpected free device >/w', exhaustion=True)
    time.sleep(11)
    command(port, 'echo Available again >/w')
    print('PASS 23 concurrent opens, exhaustion and reuse')
    for run in range(repeats):
        for script in ('wwild', 'wdefault', 'wover', 'wdraw', 'wgrid', 'wprotect',
                       'wplot', 'w80', 'wstack', 'wscroll', 'wcheck'):
            command(port, script)
            print(f'Round {run+1}  {script}', flush=True)
            if pause:
                time.sleep(pause)
        command(port, 'window /w2 size', '62 x 22')
        if usage(port) != initial:
            raise RuntimeError('Shared GP allocation changed after demo cycle')
    command(port, 'deiniz w2 w3 w4')
    command(port, 'display 1b 24 >/term')
    command(port, 'echo Descriptor reset >/term')
    command(port, 'window /w1 size', '80 x 24')
    if usage(port) != initial:
        raise RuntimeError('Shared GP allocation changed after DWEnd')
    print('PASS grid, descriptor reset, GP usage and shell responsiveness')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('device', help='Serial device connected to the Q9 /t0 shell')
    parser.add_argument('--rounds', type=int, default=2)
    parser.add_argument('--pause', type=float, default=0, help='Seconds to observe each HDMI scene')
    args = parser.parse_args()
    if args.rounds < 1 or args.pause < 0:
        parser.error('Choose at least one round and a nonnegative pause')
    serial = InstallSerial(args.device)
    try:
        test(serial, args.rounds, args.pause)
    finally:
        serial.close()
