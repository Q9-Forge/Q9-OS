#!/usr/bin/env python3
"""QEMU -> virtio-console TCP -> real Swift DriveWire RFM -> host file."""
import os
import json
import re
from pathlib import Path
import selectors
import shutil
import socket
import subprocess
import tempfile
import time

root = Path(__file__).resolve().parents[1]
server_binary = Path(os.environ.get('Q9A_DRIVEWIRE_SERVER', root.parents[3]/'DriveWire/swift/.build/release/drivewire-server'))
if not server_binary.is_file(): raise SystemExit('Build DriveWire/swift first or set Q9A_DRIVEWIRE_SERVER')
out = root/'build/rfm-test'; out.mkdir(parents=True, exist_ok=True)
# Test device attachment from a direct shell before sysgo opens /dd/CMDS.
config=json.loads((root/'init/default.json').read_text());config['initial_program']='q9sh'
config_path=out/'direct-shell.json';config_path.write_text(json.dumps(config))
subprocess.run(['sh', str(root/'build.sh'), str(out)], check=True, env={**os.environ, 'Q9A_INIT_CONFIG':str(config_path),'Q9A_RFM_TEST': '1', 'Q9A_RESIDENT_COMMANDS': 'q9sh,alias,dir,del,dump,echo,tmode,mdir,help,pwd,ident,probe,sleep,halt,version,spin'})
with tempfile.TemporaryDirectory() as tmp:
    share = Path(tmp); (share/'DD').mkdir()
    payload = ''.join(f'RFM line {n:04d}: Q9 reads a real Mac file.\r\n' for n in range(180)).encode()
    (share/'DD/hello.txt').write_bytes(payload)
    (share/'DD/init.mod').write_bytes((out/'modules/init.mod').read_bytes())
    reference = root/'build/reference/install.armv7'
    if reference.is_file(): (share/'DD/install').write_bytes(reference.read_bytes())
    (share/'DD/empty').write_bytes(b'')
    (share/'DD/subdir').mkdir()
    (share/'DD/subdir/inside.txt').write_bytes(b'inside')
    (share/'DD/subdir/inside.txt').chmod(0o755)
    (share/'DD/execute.txt').write_bytes(b'X')
    (share/'DD/execute.txt').chmod(0o755)
    (share/'DD/subdir/deep').mkdir()
    (share/'DD/.hidden').write_bytes(b'hidden')
    (share/'DD/hello.txt').chmod(0o644)
    (share/'DD/subdir').chmod(0o755)
    (share/'DD/many').mkdir()
    for i in range(513): (share/'DD/many'/('f%04d'%i)).touch()
    (share/'DD/binary').write_bytes(bytes(range(256))*33)
    with socket.socket() as reservation:
        reservation.bind(('127.0.0.1', 0)); port = reservation.getsockname()[1]
    serverlog = (out/'server.log').open('wb')
    server = subprocess.Popen([str(server_binary), '--tcp-port', str(port), '--rfm-root', str(share)], stdout=serverlog, stderr=subprocess.STDOUT)
    qemu = None
    log = bytearray()
    try:
        # Wait for listener, then let the probe disconnect retire before guest connects.
        deadline = time.monotonic()+10
        while True:
            if server.poll() is not None: raise AssertionError('DriveWire server exited')
            try:
                with socket.create_connection(('127.0.0.1', port), timeout=.1): pass
                break
            except OSError:
                if time.monotonic() > deadline: raise
                time.sleep(.05)
        time.sleep(.1)
        qemu = subprocess.Popen([shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64',
            '-machine', 'virt,gic-version=2', '-accel', 'tcg', '-cpu', 'cortex-a72', '-smp', '1', '-m', '128M',
            '-kernel', str(out/'q9boot.elf'), '-display', 'none', '-monitor', 'none', '-serial', 'stdio',
            '-global', 'virtio-mmio.force-legacy=false', '-device', 'virtio-serial-device',
            '-chardev', f'socket,id=dw,host=127.0.0.1,port={port}', '-device', 'virtconsole,chardev=dw'],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        selector = selectors.DefaultSelector(); selector.register(qemu.stdout, selectors.EVENT_READ)
        def expect(marker, start=0, timeout=15):
            end = time.monotonic()+timeout
            while marker not in log[start:]:
                if time.monotonic() > end: raise AssertionError((marker, bytes(log[-2000:])))
                for key, _ in selector.select(.1):
                    data = os.read(key.fd, 4096)
                    if not data: raise AssertionError(('QEMU exited', bytes(log)))
                    log.extend(data)
        def command(text, echo=True):
            start = len(log); qemu.stdin.write(text.encode()+b'\r'); qemu.stdin.flush()
            pos=start
            if echo:
                expect(text.encode()+b'\r\n', start)
                pos=log.index(text.encode()+b'\r\n',start)+len(text)+2
            expect(b'q9$ ',pos)
            return bytes(log[pos:log.index(b'q9$ ',pos)])
        expect(b'q9$ ')
        start = len(log); qemu.stdin.write(b'scfcheck\r'); qemu.stdin.flush()
        expect(b'scfcheck ready\r\n', start)
        # Let SCF block with a partial line, then resume with editing input.
        qemu.stdin.write(b'ab'); qemu.stdin.flush(); expect(b'ab', start)
        time.sleep(.05)
        qemu.stdin.write(b'\x08cd\r'); qemu.stdin.flush()
        expect(b'SCF readln/writeln and mode checks passed\r\n', start)
        expect(b'q9$ ', start)
        assert b'SCF line\r\n' in log[start:] and b'ignored' not in log[start:]
        assert b'SCF options: independent opens, inherited refs, dup, bounds and atomic rejection passed' in command('optcheck')
        start = len(log)
        qemu.stdin.write(b'bad\x03'); qemu.stdin.flush()
        expect(b'q9$ ', start)
        assert command('tmode intr=0 quit=0') == b''
        assert b'intr=0x00 quit=0x00' in command('tmode')
        assert command('tmode intr=3 quit=5') == b''
        initial = command('tmode')
        assert b'noupc bsb bsl echo lf' in initial and b'0x08=DELCHRL' in initial
        assert command('tmode noecho upc') == b''
        changed = command('tmode', echo=False)
        assert b'upc bsb bsl noecho lf' in changed
        assert b'noupc bsb bsl echo lf' in command('tmode -w=1', echo=False)
        assert b'options unchanged - Error #000:225' in command('tmode echo pause', echo=False)
        assert b'upc bsb bsl noecho lf' in command('tmode', echo=False)
        assert b'invalid or unsupported parameter' in command('tmode echo mystery', echo=False)
        assert b'upc bsb bsl noecho lf' in command('tmode', echo=False)
        start = len(log); qemu.stdin.write(b'optcheck line\r'); qemu.stdin.flush()
        expect(b'options line ready\r\n',start)
        qemu.stdin.write(b'Mixed\r'); qemu.stdin.flush()
        expect(b'cooked noecho/upc passed\r\n',start); expect(b'q9$ ',start)
        assert b'Mixed' not in log[start:]
        assert command('tmode noupc echo', echo=False) == b''
        assert b'noupc bsb bsl echo lf' in command('tmode')
        assert command('tmode eof=ESC') == b''
        assert b'eof=0x1B' in command('tmode') and b'0x1B=ENDOFILE' in command('tmode')
        assert command('tmode eof=^D') == b''
        assert b'invalid path' in command('tmode -w=32')
        assert b'cannot read path 31 options' in command('tmode -w=31')
        before_attach = command('mdir -e')
        for component in (b'dw0',b'rfm',b'dwio'):
            row = next(line.split() for line in before_attach.splitlines() if line.split() and line.split()[-1] == component)
            assert row[-2] == b'0', (component,row)
        assert b'Desc mod' in command('ident -m dw0')
        bulk=command('rfmcheck bulk')
        assert b'RFM bulk PASS' in bulk and b'Exit status' not in bulk,bulk
        expected=271872
        assert (share/'DD/bulk-check').read_bytes()==bytes((i*37+11)&255 for i in range(expected))
        print(bulk.decode().strip(),flush=True)
        assert b'RFM binary, bounds, inheritance, dup and exit cleanup checks passed' in command('rfmcheck')
        assert b'RFM binary, bounds, inheritance, dup and exit cleanup checks passed' in command('rfmcheck')
        attached = command('mdir -e')
        for component in (b'dw0',b'rfm',b'dwio'):
            row = next(line.split() for line in attached.splitlines() if line.split() and line.split()[-1] == component)
            assert row[-2] == b'1', (component,row)
        assert b'rfmcat' not in attached
        assert b'Data/exec directory inheritance, independence, rollback and traversal passed' in command('optcheck directories')
        assert b'/dd  /dw0' in command('alias')
        assert command('alias /games /dd/subdir') == b''
        assert command('alias /short /games') == b''
        assert b'215' in command('alias /games /short')
        assert command('chd /SHORT') == b'' and command('pwd') == b'/dw0/subdir\r\n'
        assert command('chd /dd') == b''
        assert command('alias -d short') == command('alias -d games') == b''
        assert b'/games ' not in command('alias')
        assert command('pwd') == b'/dw0\r\n' and command('pwd -x') == b'/dw0\r\n'
        assert command('chd /dd/subdir') == b''
        assert command('pwd') == b'/dw0/subdir\r\n' and command('pwd -x') == b'/dw0\r\n'
        assert b'/dw0/subdir/inside.txt' in command('dir -u')
        assert b'69 6e 73 69 64 65' in command('dump inside.txt')
        assert command('chx /dd/subdir') == b''
        assert command('chd /dd') == b''
        assert command('pwd') == b'/dw0\r\n' and command('pwd -x') == b'/dw0/subdir\r\n'
        assert b'69 6e 73 69 64 65' in command('dump -x inside.txt')
        assert b'/dw0/subdir/inside.txt' in command('dir -xu')
        assert b'Header for:      init' in command('ident init.mod')
        assert b"can't chd to /dd/missing-dir - Error #000:216" in command('chd /dd/missing-dir')
        assert command('pwd') == b'/dw0\r\n'
        assert b"can't chx to /dd/hello.txt - Error #000:214" in command('chx /dd/hello.txt')
        assert command('pwd -x') == b'/dw0/subdir\r\n'
        assert command('chx ..') == b'' and command('pwd -x') == b'/dw0\r\n'
        assert command('chd /DD') == b'' and command('pwd') == b'/dw0\r\n'
        # Builtins execute in the shell, even with an ampersand.
        assert command('chd subdir &') == b'' and command('pwd') == b'/dw0/subdir\r\n'
        assert command('chd /dd') == b''
        assert command('pwd') == b'/dw0\r\n'
        listing = command('dir')
        assert b'Directory of /dw0' in listing and b'hello.txt' in listing and b'subdir' in listing
        assert b'.hidden' not in listing
        plain = command('dir -u /dd')
        paths = plain.splitlines()
        assert b'/dd/subdir' in paths and paths == sorted(paths), paths
        all_paths = command('dir -au /dd')
        assert b'/dd/.hidden' in all_paths and b'/dd/..\r\n' in all_paths
        assert b'subdir/' in command('dir -d /dd')
        extended = command('dir -ed /dd')
        assert b'Last modified' in extended and b' ID ' in extended
        header = next(line for line in extended.splitlines() if line.startswith(b'Owner'))
        assert header.index(b'Last modified') == 8 and header.index(b'Attributes') == 22 and header.index(b'Name') == 51
        for line in extended.splitlines():
            fields = line.split()
            if len(fields) != 7 or fields[-1] not in (b'binary', b'empty', b'hello.txt', b'init.mod', b'install', b'many/', b'subdir/'):
                continue
            assert line[8:21].split() == fields[1:3], line
            assert line[22:32].strip() == fields[3], line
            assert line[33:39].strip() == fields[4] and line[38:39] != b' ', line
            assert line[40:50].strip() == fields[5] and line[49:50] != b' ', line
            assert line[51:] == fields[6], line
        hello = next(line.split() for line in extended.splitlines() if line.split() and line.split()[-1] == b'hello.txt')
        assert int(hello[-2]) == len(payload) and hello[3] == b'----r-wr', hello
        sub = next(line.split() for line in extended.splitlines() if line.split() and line.split()[-1] == b'subdir/')
        assert sub[3].startswith(b'd'), sub
        assert b'/dd/subdir/inside.txt' in command('dir -u /dd/subdir')
        assert command('dir -u /dd /dd/subdir').count(b'inside.txt') == 1
        assert b'cannot open' in command('dir /dd/hello.txt')
        assert b'cannot open' in command('dir /dd/missing-directory')
        assert b'unsupported option' in command('dir -r /dd')
        assert b'exceeds 512 visible entries' in command('dir /dd/many')
        for _ in range(35): assert b'/dd/subdir/inside.txt' in command('dir -u /dd/subdir')
        def dumped_bytes(output):
            return b''.join(
                bytes.fromhex(row.decode()) for row in re.findall(rb'^[0-9a-f]{8}  ((?:[0-9a-f]{2} ){1,16})', output, re.M))
        result = command('dump -c /dd/hello.txt')
        assert dumped_bytes(result) == payload
        assert b'00000000  79 ff 02 00' in command('dump /dd/init.mod')
        assert b'Header for:      init' in command('ident /DD/init.mod')
        if reference.is_file():
            report = command('ident /DD/install')
            assert b'ARM32/ARM64 unspecified' in report and b'Good CRC' in report and b'Good parity' in report
        assert command('dump /dd/empty') == b''
        assert b'unable to open' in command('dump /dd/missing')
        assert b'unable to open' in command('dump relative')
        for _ in range(40): assert command('dump /dd/empty') == b''
        assert dumped_bytes(command('dump -c /dd/hello.txt')) == payload
        assert b'ARM64 service and nested fork/wait checks passed.' in command('probe')
        # Shell redirections use inherited standard paths and restore the console.
        assert command('mdir >modules.txt') == b''
        modules = (share/'DD/modules.txt').read_bytes()
        assert b'Module Directory' in modules and b'q9sh' in modules
        shutil.copyfile(out/'modules/echo.mod',share/'DD/echo')
        (share/'DD/echo').chmod(0o755)
        (share/'DD/input.txt').write_bytes(b'redirected stdin\r')
        assert command('/dd/echo -z <input.txt >copy.txt') == b''
        assert (share/'DD/copy.txt').read_bytes().splitlines() == [b'redirected stdin']
        report = command('dump missing >>errors.txt')
        assert b'unable to open' not in report and b'unable to open' in (share/'DD/errors.txt').read_bytes()
        assert command('echo "a>b" >quoted.txt') == b''
        assert (share/'DD/quoted.txt').read_bytes() == b'a>b\n'
        assert command('echo shorter >-modules.txt') == b''
        assert (share/'DD/modules.txt').read_bytes() == b'shorter\n'
        assert b"can't redirect to" in command('mdir >/dd/absent/file')
        assert b"can't redirect to" in command('mdir <missing-input >bad.txt')
        assert not (share/'DD/bad.txt').exists()
        assert b"can't execute nosuch" in command('nosuch >fork.txt')
        assert command('help >help.txt') == b''
        assert b'shell:' in (share/'DD/help.txt').read_bytes()
        for i in range(35):
            assert command(f'echo restored >restore{i}.txt') == b''
        assert b'+' in command('/dd/echo background >background.txt &')
        assert command('wait') == b''
        assert (share/'DD/background.txt').read_bytes().splitlines() == [b'background']
        assert b'console restored' in command('echo console restored')
        assert b'Purpose:  remove one or more files' in command('del -?')
        assert command('del modules.txt') == b''
        assert not (share/'DD/modules.txt').exists()
        assert command('mdir >modules.txt') == b''
        assert b'Module Directory' in (share/'DD/modules.txt').read_bytes()
        assert b'unable to delete' in command('del missing-delete.txt')
        assert b'unable to delete' not in command('del -q missing-delete.txt')
        assert b'unable to delete' in command('del subdir')
        assert (share/'DD/subdir/inside.txt').read_bytes() == b'inside'
        (share/'DD/data-delete.txt').write_bytes(b'data')
        (share/'DD/subdir/exec-delete.txt').write_bytes(b'exec')
        assert command('chx subdir') == b''
        assert command('del -x exec-delete.txt') == b''
        assert not (share/'DD/subdir/exec-delete.txt').exists()
        assert command('del data-delete.txt') == b''
        assert not (share/'DD/data-delete.txt').exists()
        assert command('chx /dd') == b''
        (share/'DD/list-a.txt').write_bytes(b'a')
        (share/'DD/list-b.txt').write_bytes(b'b')
        (share/'DD/delete-list.txt').write_bytes(b'list-a.txt\rlist-b.txt\r')
        assert command('del -z <delete-list.txt') == b''
        assert not (share/'DD/list-a.txt').exists() and not (share/'DD/list-b.txt').exists()
        for i in range(35):
            assert command(f'del restore{i}.txt') == b''
            assert not (share/'DD'/f'restore{i}.txt').exists()
        assert b'console after delete' in command('echo console after delete')
        launched = command('sleep -s 20 >busy-delete.txt &')
        child = int(re.search(rb'\+(\d+)', launched)[1])
        assert b'unable to delete' in command('del busy-delete.txt')
        assert (share/'DD/busy-delete.txt').exists()
        # Same file through another name must also remain protected.
        os.link(share/'DD/busy-delete.txt', share/'DD/busy-alias.txt')
        assert b'unable to delete' in command('del busy-alias.txt')
        command(f'kill {child}'); command('wait')
        assert command('del busy-delete.txt busy-alias.txt') == b''
        assert not (share/'DD/busy-delete.txt').exists() and not (share/'DD/busy-alias.txt').exists()
        server.terminate(); server.wait(timeout=5)
        start = time.monotonic()
        assert b'unable to open' in command('dump /dd/empty')
        assert time.monotonic()-start < 3
        assert b'still alive' in command('echo still alive')
        command('mdir -e')
        qemu.stdin.write(b'halt\r'); qemu.stdin.flush(); qemu.wait(timeout=5)
        print('PASS IOMan/SCF and real DriveWire RFM: multi-buffer read, EOF, missing path, repeated opens, timeout, shell redirection, del and console recovery')
    finally:
        if qemu and qemu.poll() is None: qemu.terminate(); qemu.wait(timeout=5)
        if server.poll() is None: server.terminate(); server.wait(timeout=5)
        serverlog.close(); (out/'console.log').write_bytes(log)
