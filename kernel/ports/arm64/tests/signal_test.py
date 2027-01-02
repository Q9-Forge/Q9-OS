#!/usr/bin/env python3
"""Exercise signals, timed waits, and interrupted console reads on QEMU."""
from pathlib import Path
import os
import selectors
import shutil
import sys
import subprocess
import time

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parents[2] / 'tools/image/common'))
from resident_integrity import resident_snapshot, assert_resident_unchanged

out = root / 'build/signal-test'
env = {**os.environ, 'Q9A_VARIANT': 'console', 'Q9A_RESIDENT_COMMANDS': 'q9sh,probe,halt,sleep,spin,echo,mdir,ident'}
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


def command(line):
    start = send(line.encode() + b'\r')
    expect(b'q9$ ', start)
    return bytes(log[start:])


try:
    expect(b'q9$ ')
    before = resident_snapshot(command)
    start = send(b'probe scheduler\r')
    expect(b'q9$ ',start)
    assert b'scheduler services PASS\r\n' in log[start:],bytes(log[start:])
    start = send(b'probe signals\r')
    expect(b'q9$ ', start)
    output = bytes(log[start:])
    assert b'signal and wait PASS\r\n' in output, output
    assert b'Exit status' not in output, output
    start = send(b'probe signal-console\r')
    expect(b'signal console ready\r\n', start)
    send(b'ab')
    expect(b'ab', start)
    expect(b'signal read canceled; enter fresh line\r\n', start)
    send(b'fresh\r')
    expect(b'q9$ ', log.index(b'signal read canceled;', start))
    assert b'signal console PASS\r\n' in log[start:], bytes(log[start:])
    start = send(b'probe memory-console\r')
    expect(b'heap console ready\r\n', start)
    send(b'ab')
    expect(b'ab',start)
    expect(b'heap read canceled; enter fresh line\r\n',start)
    send(b'fresh\r')
    expect(b'q9$ ',log.index(b'heap read canceled;',start))
    assert b'heap console PASS\r\n' in log[start:],bytes(log[start:])
    # An interrupt character ends the foreground program although nobody reads the terminal.
    # Background programs and the shell stay alive, other input waits for the next prompt.
    command('sleep 3600 &')
    for program in (b'sleep 3600', b'spin', b'sleep 3600 | sleep 3600'):
        start = send(program + b'\r')
        time.sleep(1)
        assert b'q9$ ' not in log[start:], bytes(log[start:])
        interrupted = send(b'\x03')
        expect(b'q9$ ', interrupted)
        assert b'alive' in command('echo alive')
    start = send(b'sleep 1\r')
    time.sleep(.3)
    send(b'echo typed ahead\r')
    expect(b'typed ahead\r\n', log.index(b'q9$ ', start) if b'q9$ ' in log[start:] else start)
    expect(b'q9$ ', log.rindex(b'typed ahead'))
    print('PASS interrupt character without a reader: sleeping, running and piped programs')
    after = resident_snapshot(command)
    assert_resident_unchanged(before, after)
    print(f'PASS all {len(after)} resident module CRCs after signal and memory exercises')
    start = send(b'halt\r')
    expect(b'Shutting down.', start)
    assert p.wait(timeout=10) == 0
    print('ARM64 scheduler controls, signal FIFO/masks, intercepts, timed waits and read cancellation passed.')
finally:
    if p.poll() is None:
        p.terminate()
        p.wait(timeout=5)
    selector.close()
    (out / 'serial.log').write_bytes(log)
