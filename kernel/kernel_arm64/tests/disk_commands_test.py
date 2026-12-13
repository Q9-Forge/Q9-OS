#!/usr/bin/env python3
"""Boot the default QEMU system and execute utilities only available on disk."""
from pathlib import Path
import json
import os
import selectors
import socket
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
out = Path(os.environ.get('Q9A_TEST_BUILD_DIR', root/'build'))
disk_commands=json.loads((out/'rootfs/commands.json').read_text())
boot_names = json.loads((out/'bootmodules.json').read_text())
assert not set(disk_commands).intersection(boot_names), boot_names
for name in disk_commands:
    assert (out/'rootfs/DD/CMDS'/name).read_bytes() == (out/'modules'/(name+'.mod')).read_bytes()
with socket.socket() as reservation:
    reservation.bind(('127.0.0.1', 0))
    port = reservation.getsockname()[1]
with tempfile.TemporaryDirectory(prefix='q9-disk-commands-') as temp:
    dd=Path(temp)/'DD';dd.mkdir()
    text=b'Beta\r\nalpha\r\nBeta\r\n'
    (dd/'text').write_bytes(text)
    (dd/'occupied').write_bytes(b'preserve')
    (dd/'binary').write_bytes(bytes(range(256))*33)
    (dd/'knr.c').write_text('int sum(a, b)\nint a;\nint b;\n{ return a+b; }\n')
    (dd/'ansi.c').write_text('int sum(int a, int b)\n{ return a+b; }\n')
    (dd/'signature').write_bytes(b'prefix @(#)Q9 fixture\0trailer')
    env = {**os.environ, 'Q9A_BUILD_DIR': str(out), 'Q9A_DRIVEWIRE_PORT': str(port),
           'Q9A_RESIDENT_COMMANDS': 'core', 'Q9A_BOARD': 'virt', 'Q9A_BOOT_SOURCE': 'memory'}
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
    def command(text, marker=None):
        start = len(log)
        process.stdin.write(text.encode() + b'\r'); process.stdin.flush()
        expect(text.encode() + b'\r\n', start)
        begin = log.index(text.encode() + b'\r\n', start) + len(text) + 2
        expect(b'q9$ ',begin)
        reply=bytes(log[begin:log.index(b'q9$ ',begin)])
        if marker is not None: assert marker in reply,(text,reply)
        return reply
    try:
        expect(b'q9$ ')
        for name in disk_commands:
            assert (Path(temp)/'DD/CMDS'/name).is_file(), name
        listing = command('mdir', b'Module Directory')
        assert b'mfree' not in listing and b'procs' not in listing, listing
        command('mfree', b'Current total free RAM:')
        command('procs', b'sysgo')
        command('version', b'Q9 ARM64 0.2')
        command('ident -q /dd/q9boot', b' . sysgo')
        command('echo disk commands work', b'disk commands work\r\n')
        tools=Path(os.environ.get('Q9_TOOLS_ROOT',root.parents[2]/'Q9-Tools'))
        sys.path.insert(0, str(tools/'ports/common'))
        from q9_commands import commands
        manifest = commands(native=True)
        for name in manifest:
            if name=='iso2kr': command('/dd/CMDS/iso2kr --help',b'Usage:')
            else:
                report=command('/dd/CMDS/'+name+' -?')
                assert b'Usage:' in report or b'Syntax:' in report,(name,report)
        command('copy -v /dd/binary /dd/copied')
        assert (dd/'copied').read_bytes()==(dd/'binary').read_bytes()
        command('copy -r -v /dd/text /dd/copied')
        assert (dd/'copied').read_bytes()==text
        command('cmp /dd/text /dd/copied')
        command('list /dd/text',b'alpha')
        command('/dd/CMDS/help /dd/text',b'alpha')
        command('grep -i alpha /dd/text',b'alpha')
        command('count /dd/text',b'3')
        sorted_lines=command('qsort /dd/text')
        assert sorted_lines==b'Beta\r\nBeta\r\nalpha\r\n',sorted_lines
        command('rename /dd/copied renamed')
        assert not (dd/'copied').exists() and (dd/'renamed').read_bytes()==text
        command('mv /dd/renamed /dd/moved')
        assert not (dd/'renamed').exists() and (dd/'moved').read_bytes()==text
        # q9sh uses child status to abort procedures without printing it.
        (dd/'collision').write_bytes(b'rename /dd/moved occupied\recho continued\r')
        reply = command('q9sh </dd/collision', b'unable to rename file')
        assert b'continued' not in reply, reply
        assert (dd/'occupied').read_bytes()==b'preserve' and (dd/'moved').read_bytes()==text
        command('binex /dd/binary /dd/records')
        assert (dd/'records').read_bytes().startswith(b'S1')
        command('pr -t /dd/text',b'alpha')
        command('what /dd/signature',b'Q9 fixture')
        command('save -f=/dd/saved-kernel kernel',b'saved')
        assert (dd/'saved-kernel').read_bytes()==(out/'kernel.mod').read_bytes()
        command('fixmod -ue=7 /dd/saved-kernel', b'/dd/saved-kernel')
        assert int.from_bytes((dd/'saved-kernel').read_bytes()[22:24],'little')==7
        command('ident /dd/saved-kernel',b'Good CRC')
        command('setime 24 2 29 12 34 56',b'24/02/29 12:34:56')
        command('tr B b </dd/text >/dd/translated')
        assert (dd/'translated').read_bytes()==text.replace(b'B',b'b')
        command('tee /dd/teed </dd/binary')
        assert (dd/'teed').read_bytes()==(dd/'binary').read_bytes()
        command('build /dd/built </dd/text')
        assert b'alpha' in (dd/'built').read_bytes()
        command('kr2iso /dd/knr.c /dd/converted.c',b'Wrote')
        assert 'sum(' in (dd/'converted.c').read_text()
        command('iso2kr /dd/ansi.c /dd/converted-knr.c')
        assert (dd/'converted-knr.c').stat().st_size>0
        process.stdin.write(b'halt\r'); process.stdin.flush()
        assert process.wait(timeout=10) == 0
        print(f'All {len(disk_commands)} utilities staged; help, binary/text I/O, copy/rename/move, sorting, module editing/save, time and converters passed.')
    finally:
        if process.poll() is None:
            import signal
            os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=5)
        selector.close()
        (out/'disk-commands-test.log').write_bytes(log)
