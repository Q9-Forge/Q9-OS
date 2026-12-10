#!/usr/bin/env python3
"""Exercise real PIPEMAN modules and concurrent shell pipelines on QEMU."""
from pathlib import Path
import json
import os
import selectors
import re
import socket
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
out = Path(os.environ.get('Q9A_TEST_BUILD_DIR', root/'build/pipe'))
out.mkdir(parents=True,exist_ok=True)
with socket.socket() as reservation:
    reservation.bind(('127.0.0.1', 0))
    port = reservation.getsockname()[1]
with tempfile.TemporaryDirectory(prefix='q9-pipes-') as temp:
    dd=Path(temp)/'DD';dd.mkdir()
    text=b'Beta\r\nalpha\r\nBeta\r\n'
    (dd/'text').write_bytes(text)
    (dd/'occupied').write_bytes(b'preserve')
    (dd/'binary').write_bytes(bytes(range(256))*33)
    (dd/'knr.c').write_text('int sum(a, b)\nint a;\nint b;\n{ return a+b; }\n')
    (dd/'ansi.c').write_text('int sum(int a, int b)\n{ return a+b; }\n')
    (dd/'signature').write_bytes(b'prefix @(#)Q9 fixture\0trailer')
    env = {**os.environ, 'Q9A_BUILD_DIR': str(out), 'Q9A_DRIVEWIRE_PORT': str(port),
           'Q9A_RESIDENT_COMMANDS': 'core', 'Q9A_PIPE_TEST':'1', 'Q9A_BOARD': 'virt', 'Q9A_BOOT_SOURCE': 'memory'}
    process = subprocess.Popen(['sh', str(root/'run_rfm.sh'), temp], env=env,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        start_new_session=True)
    log = bytearray()
    selector = selectors.DefaultSelector()
    selector.register(process.stdout, selectors.EVENT_READ)
    def expect(marker, start=0):
        deadline = time.monotonic() + 30
        while marker not in log[start:]:
            if time.monotonic() > deadline:
                raise AssertionError((marker, bytes(log[-3000:])))
            for key, _ in selector.select(.1):
                data = os.read(key.fd, 4096)
                if not data:
                    raise AssertionError(('launcher exited', bytes(log[-3000:])))
                log.extend(data)
    def command(text, marker=None, status=0):
        start = len(log)
        process.stdin.write(text.encode() + b'\r'); process.stdin.flush()
        expect(text.encode() + b'\r\n', start)
        begin = log.index(text.encode() + b'\r\n', start) + len(text) + 2
        expect(b'q9$ ',begin)
        reply=bytes(log[begin:log.index(b'q9$ ',begin)])
        if marker is not None: assert marker in reply,(text,reply)
        if status: assert f'Exit status {status}'.encode() in reply,(text,reply)
        else: assert b'Exit status' not in reply,(text,reply)
        return reply
    try:
        expect(b'q9$ ')
        boot_names=json.loads((out/'bootmodules.json').read_text())
        assert 'pipeman' in boot_names and 'pipe' in boot_names
        import shutil
        shutil.copyfile(out/'modules/pipecheck.mod',dd/'CMDS/pipecheck');(dd/'CMDS/pipecheck').chmod(0o755)
        command('pipecheck',b'cleanup PASS')
        command('echo pipe-one ! count -l',b'1')
        command('echo pipe-two | grep pipe-two',b'pipe-two')
        command('echo multi ! grep multi ! count -l',b'1')
        command('list /dd/text ! qsort > /dd/sorted')
        assert (dd/'sorted').read_bytes()==b'Beta\r\nBeta\r\nalpha\r\n'
        command('tee /dd/first < /dd/binary | tee /dd/second > /dd/third')
        assert all((dd/name).read_bytes()==(dd/'binary').read_bytes() for name in ('first','second','third'))
        command('echo quoted "a|b!c"',b'a|b!c')
        command('echo malformed |',b'Invalid pipeline syntax')
        command('echo malformed || count',b'Invalid pipeline syntax')
        command('echo bad > /dd/must-not-exist |',b'Invalid pipeline syntax')
        assert not (dd/'must-not-exist').exists()
        command('echo bad > /dd/must-not-exist | exit',b'external commands')
        assert not (dd/'must-not-exist').exists()
        command('echo bad | no-such-command',b'Cannot start pipeline')
        command('echo after-failure',b'after-failure')
        command('echo named > /pipe/message')
        command('dir /pipe',b'message')
        command('dir -e /pipe',b'message')
        command('list /pipe/message',b'named')
        command('echo disposable > /pipe/discard')
        command('del /pipe/discard')
        command('echo background ! count -l &',b'[')
        command('sleep 3')
        command('echo after-background',b'after-background')
        # Warm retained tables, then repeated open/fork/dup/close must not leak.
        command('echo warm ! grep warm',b'warm')
        def free_bytes():
            report=command('mfree -e')
            return sum(int(n,16) for n in re.findall(rb'\$[0-9a-fA-F]{16} \$([0-9a-fA-F]{16})',report))
        before=free_bytes();assert before>100*1024*1024,before
        for i in range(20): command('echo repeated ! grep repeated ! qsort',b'repeated')
        after=free_bytes();assert before==after,(before,after)
        process.stdin.write(b'halt\r'); process.stdin.flush()
        assert process.wait(timeout=10) == 0
        print('PIPEMAN anonymous/named pipes, concurrent pipelines, binary backpressure, redirection, failures and background passed.')
    finally:
        if process.poll() is None:
            import signal
            os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=5)
        selector.close()
        (out/'pipe-test.log').write_bytes(log)
