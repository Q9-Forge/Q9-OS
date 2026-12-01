#!/usr/bin/env python3
"""Boot the default sysgo and verify banner ownership and shell restart."""
from pathlib import Path
import os
import re
import selectors
import shutil
import subprocess
import time

root = Path(__file__).resolve().parents[1]
out = root / 'build/sysgo-test'
env = {**os.environ, 'Q9A_VARIANT': 'console', 'Q9A_RESIDENT_COMMANDS': 'all'}
env.pop('Q9A_INIT_CONFIG', None)
subprocess.run(['sh', str(root / 'build.sh'), str(out)], env=env, check=True)
qemu = shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
p = subprocess.Popen([qemu, '-machine', 'virt,gic-version=2', '-cpu', 'cortex-a72',
    '-m', '128M', '-kernel', str(out / 'q9boot.elf'), '-display', 'none',
    '-monitor', 'none', '-serial', 'stdio'], stdin=subprocess.PIPE,
    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
selector = selectors.DefaultSelector()
selector.register(p.stdout, selectors.EVENT_READ)
log = bytearray()


def expect(marker, start=0):
    deadline = time.monotonic() + 10
    while marker not in log[start:]:
        remaining = deadline - time.monotonic()
        assert remaining > 0, bytes(log)
        for key, _ in selector.select(remaining):
            data = os.read(key.fileobj.fileno(), 4096)
            assert data, bytes(log)
            log.extend(data)


def send(command):
    start = len(log)
    p.stdin.write(command)
    p.stdin.flush()
    return start


try:
    expect(b'q9> ')
    assert log.count(b'Q9 Operating System\r\n') == 1
    assert b'Q9 ARM64:' not in log and b'Q9 boot:' not in log
    expect(b'  ARM64\r\n')
    start = send(b'procs\r')
    expect(b'Module & I/O', start)
    expect(b'q9> ', log.index(b'Module & I/O', start))
    rows = bytes(log[start:]).splitlines()
    assert any(b'sysgo' in row and row.split()[0] == b'1' for row in rows), rows
    assert any(b'q9sh' in row and row.split()[:2] == [b'2', b'1'] for row in rows), rows
    for command in [b'exit\r', b'\x04']:
        start = send(command)
        expect(b'Q9 ARM64 shell (EL0).', start)
        expect(b'q9> ', start)
        assert log.count(b'Q9 Operating System\r\n') == 1
    start = send(b'echo sysgo-ok\r')
    expect(b'sysgo-ok\r\nq9> ', start)
    # Reproduce a killed nested sysgo leaving two shells sharing stdin.
    for command in (b'sysgo\r', b'q9sh\r'):
        start=send(command)
        expect(b'Q9 ARM64 shell (EL0).',start)
        expect(b'q9> ',log.index(b'Q9 ARM64 shell (EL0).',start))
    start=send(b'kill 3\r')
    expect(b'Exit status 4',start)
    expect(b'q9> ',log.index(b'Exit status 4',start))
    def listing():
        start=send(b'procs\r')
        expect(b'Module & I/O',start)
        expect(b'q9> ',log.index(b'Module & I/O',start))
        rows={}
        for row in bytes(log[start:]).splitlines():
            fields=row.split()
            if len(fields)==10 and fields[0].isdigit(): rows[int(fields[0])]=fields
        return rows
    rows=listing()
    assert rows[4][1]==b'0' and rows[5][1]==b'4',rows
    # Slow input gives competing readers time to run between every character.
    for _ in range(6):
        start=len(log)
        for byte in b'kill 999999\r':
            p.stdin.write(bytes([byte]));p.stdin.flush();time.sleep(0.02)
        expect(b'kill 999999\r\nCannot signal process.\r\nq9> ',start)
        assert b'Cannot fork command' not in log[start:],bytes(log[start:])
    start=send(b'kill 4\r')
    expect(b'q9> ',start)
    rows=listing()
    assert 4 not in rows and rows[5][1]==b'0',rows
    # kill remains a builtin whichever waiting shell receives the complete line.
    start=send(b'kill 1\r')

    expect(b'Shutting down.', start)
    assert p.wait(timeout=10) == 0
    print('ARM64 sysgo restart, nested shell ReadLn serialization, orphaning and kill builtins passed.')
finally:
    if p.poll() is None:
        p.terminate()
        p.wait(timeout=5)
    selector.close()
    (out / 'serial.log').write_bytes(log)
