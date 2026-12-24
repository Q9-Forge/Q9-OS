#!/usr/bin/env python3
"""Boot the default sysgo and verify banner ownership and shell restart."""
from pathlib import Path
import argparse
import os
import re
import selectors
import shutil
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--boot-only', action='store_true', help='test the banner and timing with a minimal shell image')
boot_only = parser.parse_args().boot_only
root = Path(__file__).resolve().parents[1]
out = root / ('build/sysgo-boot' if boot_only else 'build/sysgo-test')
env = {**os.environ, 'Q9A_VARIANT': 'console', 'Q9A_RESIDENT_COMMANDS': 'q9sh' if boot_only else 'q9sh,procs,echo,halt,tmode'}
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
    expect(b'q9$ ')
    assert b'Q9 Operating System' not in log
    assert b'Q9 ARM64:' not in log and b'Q9 boot:' not in log
    expect(b'Q9-OS/ARM64 0.2')
    if env.get('Q9_BOOT_TIMING') == '1':
        marks = re.findall(rb'^Boot ms (\d+) ([^\r]+)', log, re.M)
        assert [stage for _, stage in marks] == [
            b'loader ready', b'bootfile ready', b'handoff', b'kernel entry',
            b'modules placed', b'runtime', b'modules registered', b'initial process'], marks
        times = [int(t) for t, _ in marks]
        assert times == sorted(times)
        match = re.search(rb'Boot ticks: sysgo (\d+) banner (\d+) dirs (\d+) startup (\d+)', log)
        assert match, bytes(log)
        ticks = list(map(int, match.groups()))
        assert ticks == sorted(ticks)
    else:
        assert b'Boot ms ' not in log and b'Boot ticks:' not in log
    if boot_only:
        print('ARM64 SysGo banner and boot timing checks passed.')
        raise SystemExit(0)
    start = send(b'procs\r')
    expect(b'Module & I/O', start)
    expect(b'q9$ ', log.index(b'Module & I/O', start))
    rows = bytes(log[start:]).splitlines()
    assert any(b'sysgo' in row and row.split()[0] == b'1' for row in rows), rows
    assert any(b'q9sh' in row and row.split()[:2] == [b'2', b'1'] for row in rows), rows
    for command in [b'exit\r', b'\x04']:
        start = send(command)
        expect(b'q9$ ', start)
        assert b'Q9-OS/ARM64' not in log[start:]
    start = send(b'echo sysgo-ok\r')
    expect(b'sysgo-ok\r\nq9$ ', start)
    # Recall, edit in the middle, restore a draft and complete a builtin.
    for keys, result in [(b'\x1b[A\x1b[H\x1b[F2\r', b'sysgo-ok2'),
                         (b'echo ac\x1b[Db\r', b'abc'),
                         (b'echo draft\x10\x0e\r', b'draft'),
                         (b'ech\tcompleted\r', b'completed')]:
        start = send(keys)
        expect(b'\n' + result + b'\r\nq9$ ', start)
    # Recall over a longer draft from mid-line. WinMan interprets ESC as
    # a display command, so ANSI erase would move the hardware cursor.
    start = send(b'echo much-longer-draft\x02\x1b[A' + b'\x1b[D'*9 + b'X\r')
    expect(b'\nXcompleted\r\nq9$ ',start)
    assert b'\x1b[K' not in log[start:] and log[start:].count(b'q9$ ') == 1, bytes(log[start:])
    start = send(b'tmode\r')
    expect(b'0x02=MOVELEFT',start)
    expect(b'home=MOVEBEG',start)
    expect(b'insert=INSRTMODE delete=DELCHRU',start)
    expect(b'0x1A=MOVEBEG', start)
    expect(b'q9$ ',start)
    for option, keys, result in [
            (b'home=moveend',b'echo abc\x1b[D\x1b[HZ',b'abcZ'),
            (b'home=default',b'abc\x1bOHecho \x1bOFZ',b'abcZ'),
            (b'delete=delchrl',b'echo abc\x1b[D\x1b[3~',b'ac'),
            (b'delete=default',b'echo abc\x1b[D\x1b[3~',b'ab'),
            (b'insm',b'echo ac\x1b[D\x1b[2~b\x1b[2~',b'ab'),
            (b'insm',b'echo '+b'x'*166+b'\x1b[7~\x1b[8~\x1b[D\x1b[3~Z',b'x'*165+b'Z'),
            (b'noinsm',b'echo ac\x02b',b'ab'),
            (b'insm',b'echo ac\x02b',b'abc'),
            (b'moveleft=17',b'echo ac\x11b',b'abc'),
            (b'delchru=17',b'echo abc\x02\x11',b'ab')]:
        start = send(b'tmode '+option+b'\r')
        expect(b'q9$ ',start)
        start = send(keys+b'\r')
        expect(b'\n'+result+b'\r\nq9$ ',start)
    # Reproduce a killed nested sysgo leaving two shells sharing stdin.
    for command in (b'sysgo\r', b'q9sh\r'):
        start=send(command)
        expect(b'q9$ ',start)
    start=send(b'kill 3\r')
    expect(b'q9$ ',start)
    def listing():
        start=send(b'procs\r')
        expect(b'Module & I/O',start)
        # The other editor can print its prompt before procs writes.
        expect(b'q9$ ',start)
        expect(b'\n    5 ',log.index(b'Module & I/O',start))
        expect(b'q9sh\r\n',log.index(b'\n    5 ',log.index(b'Module & I/O',start)))
        rows={}
        for row in bytes(log[start:]).splitlines():
            fields=row.split()
            if len(fields)==10 and fields[0].isdigit(): rows[int(fields[0])]=fields
        return rows
    rows=listing()
    assert rows[4][1]==b'0' and rows[5][1]==b'4',rows
    start=send(b'discard-me\x03')
    expect(b'^C\r\nq9$ ',start)
    start=send(b'echo edit-ox\x08k\r')
    expect(b'edit-ok\r\n', start)
    expect(b'q9$ ', start)
    start=send(b'ech\t')
    time.sleep(0.15)
    send(b'owned\r')
    expect(b'\nowned\r\nq9$ ',start)
    # Slow input gives competing readers time to run between every character.
    for _ in range(6):
        start=len(log)
        for byte in b'kill 999999\r':
            p.stdin.write(bytes([byte]));p.stdin.flush();time.sleep(0.02)
        expect(b"kill 999999\r\nq9sh: can't kill 999999 - Error #",start)
        expect(b'q9$ ',start)
        assert b'Cannot fork command' not in log[start:],bytes(log[start:])
    start=send(b'kill 4\r')
    expect(b'q9$ ',start)
    rows=listing()
    assert 4 not in rows and rows[5][1]==b'0',rows
    # kill remains a builtin whichever waiting shell receives the complete line.
    start=send(b'kill 1\r')

    expect(b'kill 1\r\n', start)
    assert p.wait(timeout=10) == 0
    print('ARM64 sysgo restart, nested shell edit serialization, orphaning and kill builtins passed.')
finally:
    if p.poll() is None:
        p.terminate()
        p.wait(timeout=5)
    selector.close()
    (out / 'serial.log').write_bytes(log)
