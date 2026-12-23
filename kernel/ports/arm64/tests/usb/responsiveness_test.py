"""Measure Pi 400 USB shell and mouse status latency without logging console data."""
import argparse
import os
import re
import select
import time
from pathlib import Path
from window_hardware import InstallSerial


def ask(port, line, timeout=20):
    port.write(line.encode('ascii') + b'\r')
    start = time.monotonic()
    reply = bytearray()
    while True:
        if reply.endswith(b'q9$ ') or (line == 'free &' and b'q9$ ' in reply):
            break
        left = timeout - (time.monotonic() - start)
        if left <= 0 or not select.select([port.fd], [], [], left)[0]:
            raise TimeoutError(line)
        data = os.read(port.fd, 4096)
        if not data:
            raise EOFError(line)
        reply.extend(data)
    return time.monotonic() - start, bytes(reply).lower()


def local_shell_during_join(rows):
    # The startup shell also has SysGo as its parent. Require the join to
    # have detached from that shell before counting the interactive shell.
    processes = [fields for line in rows.splitlines()
                 if len(fields := line.split()) == 10 and fields[0].isdigit()]
    return (any(p[1] == b'0' and p[-1] == b'wifijoin' for p in processes)
            and any(p[1] == b'1' and p[6] == b'w' and p[-1] == b'q9sh'
                    for p in processes))


def sample(port, task, timeout, *, require_shell_since=None):
    start = time.monotonic()
    samples = []
    missing = 0
    while time.monotonic() - start < timeout:
        elapsed, rows = ask(port, 'procs')
        if task not in rows:
            missing += 1
            if samples and missing >= 2:
                break
            time.sleep(.05)
            continue
        missing = 0
        if require_shell_since is not None and local_shell_during_join(rows):
            print(f'Local shell observed during Wi-Fi join by {time.monotonic()-require_shell_since:.2f}s')
            require_shell_since = None
        mouse, status = ask(port, 'window /w1 mouse')
        if b'mouse ' not in status or b'buttons' not in status:
            raise RuntimeError('Mouse status unavailable')
        samples.append(max(elapsed, mouse))
        time.sleep(.05)
    else:
        raise TimeoutError('Did not observe start and finish of ' + task.decode())
    if require_shell_since is not None:
        raise RuntimeError('Local shell was not observed during background Wi-Fi join')
    print(f'{task.decode()}: {len(samples)} samples, {time.monotonic()-start:.2f}s elapsed, longest response {max(samples):.3f}s')
    return max(samples)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('port')
    parser.add_argument('--reboot', action='store_true', required=True,
                        help='restart the idle Pi to exercise Wi-Fi and the first free call')
    parser.add_argument('--background-wifi', action='store_true',
                        help='require an interactive local shell while wifijoin runs')
    args = parser.parse_args()
    port = InstallSerial(args.port)
    try:
        ask(port, '')
        reset = time.monotonic()
        port.write(b'reboot\r')
    finally:
        port.close()
    time.sleep(3)
    deadline = time.monotonic() + 90
    while not Path(args.port).exists():
        if time.monotonic() > deadline:
            raise TimeoutError('USB did not return')
        time.sleep(.2)
    print(f'Reset to USB enumeration: {time.monotonic()-reset:.2f}s')
    port = InstallSerial(args.port)
    try:
        ask(port, '')
        # Discard the startup prompt and the response to the blank line.
        while select.select([port.fd], [], [], .25)[0]:
            os.read(port.fd, 4096)
        _, uptime = ask(port, 'uptime')
        seconds = re.search(rb'(\d+) seconds', uptime)
        print(f'Reset to shell: {time.monotonic()-reset:.2f}s, kernel uptime:',
              int(seconds.group(1)) if seconds else 'unavailable')
        wifi = sample(port, b'wifijoin', 40,
                      require_shell_since=reset if args.background_wifi else None)
        if b'reply' not in ask(port, 'ping')[1]:
            raise RuntimeError('No gateway reply')
        _, output = ask(port, 'free &', 5)
        if b'free of' in output and b'scanning' not in output:
            print('Cached on mount, skipping cold scan')
            scan = 0
        else:
            scan = sample(port, b'free', 40)
        elapsed, reply = ask(port, 'free')
        if b'free of' not in reply or b'scanning' in reply:
            raise RuntimeError('Expected cached disk space')
        print(f'Cached free: {elapsed:.3f}s')
        if max(wifi, scan) >= .5:
            raise RuntimeError('A response exceeded one default blink interval')
    finally:
        port.close()


if __name__ == '__main__':
    main()
