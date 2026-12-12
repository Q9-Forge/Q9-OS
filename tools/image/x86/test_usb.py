"""Smoke-test a BIOS USB boot with neither a host kernel nor an IDE disk."""
import json
import os
import socket
import tempfile
from pathlib import Path
import select
import subprocess
import sys
import time


def exchange(process, command=None):
    if command:
        process.stdin.write(command.encode() + b'\r')
        process.stdin.flush()
    data = bytearray()
    deadline = time.monotonic() + 20
    while not data.endswith(b'q9$ '):
        if not select.select([process.stdout], [], [], max(0, deadline - time.monotonic()))[0]:
            raise TimeoutError(f'{command}: {data!r}')
        block = os.read(process.stdout.fileno(), 4096)
        if not block:
            raise RuntimeError(f'QEMU exited during {command}: {data!r}')
        data.extend(block)
    return bytes(data).replace(b'\r', b'\n')


def local_console(vm, work):
    """Inject real keyboard scan codes and inspect the color text buffer."""
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(work / 'monitor'))
        with sock.makefile('rwb') as stream:
            def execute(name, **arguments):
                stream.write(json.dumps(dict(execute=name, arguments=arguments)).encode() + b'\n')
                stream.flush()
                while True:
                    reply = json.loads(stream.readline())
                    if 'event' not in reply:
                        assert 'return' in reply, reply
                        return reply['return']

            def screen():
                path = work / 'screen'
                execute('pmemsave', val=0xb8000, size=4000, filename=str(path))
                return path.read_bytes()[::2]

            def expect(needle):
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline:
                    data = screen()
                    if needle in data:
                        return data
                    time.sleep(0.05)
                raise RuntimeError([data[i:i+80].rstrip() for i in range(0, len(data), 80)])

            def type_keys(keys):
                for key in keys.split():
                    execute('send-key', keys=[dict(type='qcode', data=k) for k in key.split('+')],
                            **{'hold-time': 20})
                    time.sleep(0.06)

            assert 'QMP' in json.loads(stream.readline())
            execute('qmp_capabilities')
            initial = expect(b'q9$ ')
            assert b'Welcome to Q9-OS/x86 pure Q9 system!' in initial
            assert b'Q9-OS/x86 startup complete' in initial
            type_keys('m f r x backspace e e ret')
            expect(b'Current total free RAM:')
            type_keys('e c h o spc shift+q 9 shift+2 ret')
            expect(b'Q9@' + b' ' * 77 + b'q9$ ')
            type_keys('m d i r spc minus u ret')
            expect(b'scpc')
            type_keys('v e r ret')
            final = expect(b'Q9-OS q9sh (shared shell)')
            assert b'Welcome to' not in final
            assert b'Q9-OS q9sh (shared shell)' in exchange(vm, 'ver')


def test(image, memory, work):
    args = ['qemu-system-i386', '-machine', 'pc', '-m', str(memory), '-usb',
            '-drive', f'if=none,id=stick,format=raw,readonly=on,file={image}',
            '-device', 'usb-storage,drive=stick,bootindex=1', '-no-reboot',
            '-qmp', f'unix:{work}/monitor,server=on,wait=off',
            '-display', 'none', '-monitor', 'none', '-serial', 'stdio']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            startup = exchange(vm)
            assert b'Q9-OS/x86 q9sh ready' in startup, startup
            local_console(vm, work)
            modules = exchange(vm, 'mdir -u')
            assert b'rbram' in modules and b'rbata' not in modules, modules
            memory_info = exchange(vm, 'mfree')
            assert b'Current total free RAM:' in memory_info, memory_info
            assert b'usbtest' not in exchange(vm, 'dir /dd')
            exchange(vm, 'echo RAM_DISK_OK >/dd/usbtest')
            result = exchange(vm, 'list /dd/usbtest')
            assert b'RAM_DISK_OK' in result, result
            print(f'PASS {memory} MiB: USB BIOS boot, COM1, VGA, keyboard, scroll, startup, mdir, mfree, RAM disk write/read')
        finally:
            vm.terminate()


if __name__ == '__main__':
    for size in (64, 4096):
        with tempfile.TemporaryDirectory(dir="/tmp") as directory:
            test(Path(sys.argv[1]), size, Path(directory))
