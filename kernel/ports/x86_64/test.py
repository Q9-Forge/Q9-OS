"""Boot the real native Q9 bootstrap with and without remapped high RAM."""
from pathlib import Path
import os
import re
import select
import tempfile
import time
import subprocess
import sys

image = Path(sys.argv[1])/'multiboot.elf'
def boot(mib, cpu):

    vm = subprocess.run(['qemu-system-x86_64', '-machine', 'pc', '-cpu', cpu,
                         '-m', str(mib), '-kernel', image, '-nic', 'none',
                         '-nodefaults', '-display', 'none', '-serial', 'stdio',
                         '-no-reboot', '-device', 'isa-debug-exit,iobase=0xf4,iosize=4'],
                        capture_output=True, timeout=15)
    return vm


assert boot(128, 'qemu32').returncode == 5
for mib in (128, 4096, 8192, 32768):
    vm = boot(mib, 'max')
    print(mib, vm.stdout.decode(errors='replace'), vm.stderr.decode(errors='replace'),flush=True)
    assert vm.returncode == 1 and b'Q9 x86-64: BOOTSTRAP PASS' in vm.stdout
    assert b'Q9 x86-64: CONTEXT PASS' in vm.stdout
    total, page = map(int, re.search(rb'Arena MiB: (\d+)  Tested page MiB: (\d+)', vm.stdout).groups())
    assert mib-16 <= total < mib
    assert (page >= 4096) == (mib >= 4096)


def shell(mib, stream, *, damaged=False, bios=False):
    args = ['qemu-system-x86_64', '-machine', 'pc', '-cpu', 'max', '-m', str(mib),
            '-nic', 'none', '-nodefaults', '-display', 'none', '-serial', 'stdio', '-no-reboot']
    if bios:
        args += ['-usb', '-drive', f'file={stream},format=raw,if=none,id=u,snapshot=on',
                 '-device', 'usb-storage,drive=u,bootindex=1']
    else:
        args += ['-kernel', image.with_name('shell.elf'), '-initrd', stream]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        def expect(marker, command=None):
            if command is not None:
                vm.stdin.write(command + b'\r')
                vm.stdin.flush()
            deadline = time.monotonic() + 10
            seen = bytearray()
            while marker not in seen:
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not select.select([vm.stdout], [], [], remaining)[0]:
                    raise AssertionError((marker, seen[-512:]))
                data = os.read(vm.stdout.fileno(), 4096)
                if not data:
                    raise AssertionError((marker, seen[-512:]))
                seen.extend(data)
                assert b'fault at' not in seen and b'kernel exception' not in seen, seen[-512:]
            return seen
        try:
            if damaged:
                expect(b'invalid boot module stream')
                print('Corrupt boot stream rejected')
                return
            prompt = b'q9$ '
            banner = b'Q9-OS/x86-64 q9sh ready'
            startup = expect(prompt)
            assert banner in startup
            if bios:
                assert b'Q9USB1?' in startup
            memory = expect(prompt, b'mfree -e')
            assert b'Current total free RAM' in memory
            if mib == 8192:
                assert b'7.99 GB' in memory and b'$0000000100000000' in memory
            directory = expect(prompt, b'mdir')
            for name in (b'kernel', b'ioman', b'q9sh', b'mfree'):
                assert name in directory
            assert b'\r\nparent\r\n' in expect(prompt, b'echo parent')
            assert banner in expect(prompt, b'q9sh')
            assert b'\r\nchild\r\n' in expect(prompt, b'echo child')
            assert banner not in expect(prompt, b'exit')
            assert b'\r\nresumed\r\n' in expect(prompt, b'echo resumed')
            vm.stdin.write(b'\x03')
            vm.stdin.flush()
            assert b'^C' in expect(prompt)
            assert b'\r\nalive\r\n' in expect(prompt, b'echo alive')
            print(mib, 'MiB shell fork, exit and resume passed')
        finally:
            vm.kill()


stream = image.with_name('q9boot')
for mib in (128, 8192):
    shell(mib, stream)
shell(8192, image.with_name("q9-usb.img"), bios=True)
with tempfile.TemporaryDirectory() as folder:
    damaged = Path(folder)/'badboot'
    data = bytearray(stream.read_bytes())
    data[-1] ^= 1
    damaged.write_bytes(data)
    shell(128, damaged, damaged=True)
