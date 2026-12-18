"""Boot trusted local preview downloads using disposable QEMU guests."""
import argparse
import gzip
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools/image/x86'))
from test_usb import exchange as read_prompt


def exchange(vm, command=None):
    if command:
        # Do not overrun the emulated UART when a script starts another shell.
        for line in command.split('\r'):
            time.sleep(.15)
            for byte in line.encode()+b'\r':
                vm.stdin.write(bytes([byte]))
                vm.stdin.flush()
                time.sleep(.01)
    return read_prompt(vm, timeout=60 if command is None else 12)

platforms = {'arm64-virt':'ARM64', 'riscv64':'RV64', 'x86':'x86', 'x86-64':'x86-64', 'pizero':'Pi Zero'}


def check(folder, target, work):
    reports = [p for p in folder.glob('q9-*.json') if json.loads(p.read_text())['target'] == target]
    if len(reports) != 1:
        raise ValueError(f'expected one {target} manifest')
    report = json.loads(reports[0].read_text())
    artifact = folder/report['artifact']
    if report['target'] != target or hashlib.sha256(artifact.read_bytes()).hexdigest() != report['sha256']:
        raise ValueError(f'{target} artifact and manifest disagree')
    pc = target.startswith('x86')
    if target == 'pizero':
        disk = work/'sd.img'
        with disk.open('wb') as out:
            with gzip.open(artifact) as src:
                sector = src.read(512)
                offset = int.from_bytes(sector[454:458], 'little')*512
                out.write(sector)
                shutil.copyfileobj(src, out)
            out.truncate(4 << 30)  # sparse SDHC card, retaining the image partition
        subprocess.run(['mcopy','-i',f'{disk}@@{offset}','::/q9zero.img',work/'loader'],check=True)
        cmd = ['qemu-system-arm','-M','raspi0','-display','none','-serial','stdio',
               '-drive','if=sd,file=sd.img,format=raw,snapshot=on',
               '-device','loader,file=loader,addr=0x8000,cpu-num=0,force-raw=on']
    elif pc:
        (work/'usb.img').write_bytes(gzip.decompress(artifact.read_bytes()))
        emulator = 'qemu-system-i386' if target == 'x86' else 'qemu-system-x86_64'
        cmd = [emulator,'-cpu','max','-m','256','-usb','-drive',
               'file=usb.img,format=raw,if=none,id=u,snapshot=on',
               '-device','usb-storage,drive=u,bootindex=1','-nic','none',
               '-display','none','-serial','stdio','-no-reboot']
    else:
        with tarfile.open(artifact) as archive:
            archive.extractall(work, filter='data')
        # The temporary DriveWire share doubles as a script fixture.
        procedure = work/'Q9/share/DD/borrow'
        procedure.write_bytes(b'q9sh </1\recho resumed\r')
        procedure.with_name('borrow2').write_bytes(
            b'q9sh >/dd/reply </2\rlist /dd/reply\recho resumed2\r')
        procedure.with_name('borrow0').write_bytes(
            b'q9sh </0\recho script-input\rexit\recho resumed0\r')
        cmd = ['sh','Q9/run.sh']
    with subprocess.Popen(cmd, cwd=work, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          start_new_session=True) as vm:
        try:
            lines = [s for s in exchange(vm).splitlines() if s]
            if pc and lines[:1] == [b'Q9USB1?']:
                lines.pop(0)  # COM1 update handshake
            expected = f'Q9-OS/{platforms[target]} '.encode()
            if len(lines) != 2 or not lines[0].startswith(expected) or not lines[0][len(expected):].strip() or lines[1] != b'q9$ ':
                raise RuntimeError(f'{target} unexpected boot output {lines[:6]}')
            if b'Q9 setup' not in exchange(vm, 'setup'):
                raise RuntimeError('missing setup command')
            if b'Invalid UTC offset' not in exchange(vm, 'setup +1459'):
                raise RuntimeError('invalid UTC offset accepted')
            exchange(vm,'setup +0530')
            if b'TZOFFSET=+0530' not in exchange(vm,'env'):
                raise RuntimeError('setup did not set the shell environment')
            if target != 'x86-64':
                reply = exchange(vm,'setup save')
                if b'Verified /dd/SYS/setup.cfg' not in reply:
                    raise RuntimeError(f'setup write failed {reply!r}')
                if b'already exist' not in exchange(vm,'setup save'):
                    raise RuntimeError('setup overwrote existing settings')
                exchange(vm,'unset TZOFFSET')
                exchange(vm,'q9sh')
                if b'TZOFFSET=+0530' not in exchange(vm,'env'):
                    raise RuntimeError('new shell did not restore settings')
                exchange(vm,'exit')
                exchange(vm,'setup reset')
                if b'No saved preferences' not in exchange(vm,'setup'):
                    raise RuntimeError('setup reset failed')
            print('PASS',target,'setup',flush=True)
            for name, marker in [('mdir', b'kernel'), ('mfree', b'Current total free RAM')]:
                output = exchange(vm, name)
                if name == 'mdir' and target in ('pizero', 'x86'):
                    modules = set(re.findall(rb'[A-Za-z0-9_]+', output.lower()))
                    from inventory import expand
                    for path in ('MODULES/'+n for n in expand(target,'deferred')):
                        if path not in report['files'] or Path(path).name.encode() not in modules:
                            raise RuntimeError(f'{target} missing startup module {path}')
                if marker not in output:
                    raise RuntimeError(f'{target} failed {name}')
            if target in ('arm64-virt','riscv64'):
                child = exchange(vm, '/dd/borrow')
                if expected not in child or b'resumed' in child:
                    raise RuntimeError(f'failed to borrow path 1 {child!r}')
                reply = exchange(vm, 'echo from-console')
                if b'from-console' not in reply.splitlines():
                    raise RuntimeError('nested shell did not read the console')
                result = exchange(vm, 'exit')
                if b'resumed' not in result.splitlines():
                    raise RuntimeError(f'procedure did not resume {result!r}')
                result = exchange(vm, '/dd/borrow0')
                if not all(line in result.splitlines() for line in (b'script-input',b'resumed0')):
                    raise RuntimeError(f'failed to borrow path 0 {result!r}')
                result = exchange(vm, '/dd/borrow2\recho via-stderr\rexit')
                if not all(line in result.splitlines() for line in (b'via-stderr',b'resumed2')):
                    raise RuntimeError(f'failed to borrow path 2 {result!r}')
                print('PASS', target, 'script input from paths 0, 1 and 2', flush=True)
            else:
                for path in range(3):
                    if expected not in exchange(vm, f'q9sh </{path}'):
                        raise RuntimeError(f'failed to borrow path {path}')
                    if b'kernel' not in exchange(vm, 'mdir'):
                        raise RuntimeError(f'failed to read path {path}')
                    exchange(vm, 'exit')
                print('PASS', target, 'terminal paths 0, 1 and 2', flush=True)
            print('PASS', target, 'boot, mdir, mfree', flush=True)
        finally:
            if vm.poll() is None:
                if pc or target == 'pizero':
                    vm.terminate()
                else:
                    vm.stdin.write(b'\x01x')
                    vm.stdin.flush()
                try:
                    vm.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    os.killpg(vm.pid, signal.SIGKILL)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--target', choices=platforms, action='append')
    args = parser.parse_args()
    present = {json.loads(p.read_text())['target'] for p in args.folder.glob('q9-*.json')}
    selected = args.target or [target for target in platforms if target in present]
    if not selected:
        parser.error('no emulated target in this release')
    for target in selected:
        with tempfile.TemporaryDirectory() as work:
            check(args.folder, target, Path(work))
