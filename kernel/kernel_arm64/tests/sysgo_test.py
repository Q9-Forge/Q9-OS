#!/usr/bin/env python3
"""Boot the default sysgo and verify banner ownership and shell restart."""
from pathlib import Path
import os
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
    start = send(b'halt\r')
    expect(b'Shutting down.', start)
    assert p.wait(timeout=10) == 0
    print('ARM64 sysgo banner, PID 1 supervision, exit/EOF restart and console paths passed.')
finally:
    if p.poll() is None:
        p.terminate()
        p.wait(timeout=5)
    selector.close()
    (out / 'serial.log').write_bytes(log)
