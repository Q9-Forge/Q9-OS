"""Smoke-test a BIOS USB boot with neither a host kernel nor an IDE disk."""
import json
import os
import re
import socket
import tempfile
from pathlib import Path
import select
import subprocess
import sys
import zlib
import time

from serial_install import Link, reboot
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'common'))
from path_checks import check_paths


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


def local_console(vm, work, graphics):
    """Inject real keyboard scan codes and check both console cells and displayed pixels."""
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

            def capture():
                path = work / 'display.ppm'
                execute('screendump', filename=str(path))
                header, dimensions, limit, pixels = path.read_bytes().split(b'\n', 3)
                assert (header, dimensions, limit) == (b'P6', b'1024 768', b'255')
                return pixels

            # Decode actual scanout. Match all pixels, including antialiasing,
            # against WINMAN's native and 80-column console font slots.
            font = (Path(__file__).resolve().parents[3] /
                    'driver/video/winman/fonts/console.fnt').read_bytes()
            def alphabet(width, height, offset, bg):
                palette = [bytes((level * 255 + (3 - level) * c + 1) // 3 for c in bg)
                           for level in range(4)]
                size = width * height // 4
                def glyph(ch):
                    start = offset + size * ch
                    return b''.join(palette[(value >> shift) & 3]
                                    for value in font[start:start+size] for shift in (0, 2, 4, 6))
                chars = {glyph(ch): ch for ch in range(32, 127)}
                chars[palette[0] * (height-2) * width + palette[3] * 2 * width] = 32
                return chars

            full = alphabet(12, 32, 8214, (0, 0, 0))
            blue = alphabet(8, 16, 11, (32, 64, 176))
            def read_grid(pixels, cols, rows, x, y, width, height, chars):
                data = bytearray()
                for row in range(rows):
                    for col in range(cols):
                        start = 3 * ((y + row * height) * 1024 + x + col * width)
                        cell = b''.join(pixels[i:i+width*3]
                                        for i in range(start, start+3072*height, 3072))
                        data.append(chars.get(cell, 0))
                return bytes(data)

            def screen():
                if graphics:
                    return read_grid(capture(), 80, 24, 32, 0, 12, 32, full)
                path = work / 'screen'
                execute('pmemsave', val=0xb8000, size=4000, filename=str(path))
                return path.read_bytes()[::2]

            def expect(needle, complete=False):
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline:
                    data = screen()
                    if needle in data and (not complete or 0 not in data):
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
            initial = expect(b'q9$ ', complete=True)
            assert b'Welcome to Q9-OS/x86 pure Q9 system!' in initial
            assert b'/t0 COM1' not in initial
            assert b'Q9-OS/x86 startup complete' in initial
            assert 0 not in initial
            if graphics:
                # The idle prompt must alternate in just its cursor cell,
                # including on a legacy keyboard PC with no xHCI clock.
                offset = initial.index(b'q9$ ') + 4
                x, y = 32 + 12 * (offset % 80), 32 * (offset // 80)
                def without_cursor(frame):
                    masked = bytearray(frame)
                    for row in range(y, y + 32):
                        i = 3 * (row * 1024 + x)
                        masked[i:i+36] = bytes(36)
                    return masked
                first = capture()
                deadline = time.monotonic() + 3
                while True:
                    time.sleep(0.075)
                    other = capture()
                    if other != first:
                        assert without_cursor(other) == without_cursor(first)
                        break
                    assert time.monotonic() < deadline, 'stationary text cursor'
            type_keys('b a d ctrl+c m f r x backspace e e ret')
            expect(b'Current total free RAM:')
            type_keys('e c h o spc shift+q 9 shift+2 ret')
            expect(b'Q9@' + b' ' * 77 + b'q9$ ')
            type_keys('m d i r spc minus u ret')
            # scpc scrolls off a 24-row display. Check it separately over COM1.
            expect(b'rbram')
            type_keys('v e r ret')
            final = expect(b'Q9-OS q9sh (shared shell)')
            assert b'Welcome to' not in final
            assert 0 not in expect(b'q9$ ', complete=True)
            assert b'Q9-OS q9sh (shared shell)' in exchange(vm, 'ver')
            if graphics:
                offset = screen().rindex(b'q9$ ') + 4
                x, y = 32 + 12 * (offset % 80), 32 * (offset // 80)
                before = without_cursor(capture())
                exchange(vm, 'mdir -u >/w2')
                assert without_cursor(capture()) == before, 'last close must restore full screen'
                for unit in (2, 3, 4):
                    assert b'+' in exchange(vm, f'q9sh <>>>/w{unit} &')
                time.sleep(0.4)
                # Inspect a shell blocked in an SCF read without waking it.
                listing = exchange(vm, 'paths')
                w2 = re.search(rb'(?m)^\s*(\d+) +/w2 +rw +3\s*$', listing)
                assert w2, listing
                report = exchange(vm, 'pd ' + w2[1].decode())
                assert b'SCF  Echo ' in report and re.search(rb'q9sh +0 1 2', report), report

                def overlap():
                    offset = 3 * (400 * 1024 + 600)
                    return capture()[offset:offset+3]
                assert overlap() == bytes.fromhex('20b0b0')
                type_keys('ctrl+right m f r e e ret')
                time.sleep(0.3)
                pane = read_grid(capture(), 74, 8, 136, 96, 8, 16, blue)
                assert b'Current total free RAM:' in pane, pane
                assert overlap() == bytes.fromhex('2040b0')
                type_keys('ctrl+right')
                assert overlap() == bytes.fromhex('b040b0')
                type_keys('ctrl+left')
                assert overlap() == bytes.fromhex('2040b0')
                for key in ('f2', 'f3', 'f4'):
                    type_keys('alt+' + key + ' e x i t ret')
                    time.sleep(0.2)
                assert without_cursor(capture()) == before, 'closing the last shell must restore /term'
                # Paths close before the parent shell reaps a background job.
                deadline = time.monotonic() + 3
                jobs = exchange(vm, 'procs')
                while jobs.count(b'q9sh') > 2 and time.monotonic() < deadline:
                    time.sleep(0.1)
                    jobs = exchange(vm, 'procs')
                assert jobs.count(b'q9sh') == 2, jobs
                assert b'/w2 ' not in exchange(vm, 'paths')


def serial_console(vm):
    link = Link(vm.stdout.fileno(), vm.stdin.fileno())
    for n in range(10):
        text = str(n) * 96
        result = exchange(vm, 'echo ' + text)
        assert result.count(text.encode()) == 2, result
    assert b'status 225' in exchange(vm, 'reboot -x')
    link.send(b'login\r')
    link.wait(b'User name: ', 5)
    link.send(b'guest\r')
    link.wait(b'Password: ', 5)
    assert b'Logged in as guest' in exchange(vm, 'q9')
    assert b'/dd  /r0' in exchange(vm, 'alias')
    assert b'164' in exchange(vm, 'alias /dd /h0')
    assert b'164' in exchange(vm, 'alias -d dd')
    assert b'/dd  /r0' in exchange(vm, 'alias')
    assert b"can't set system time" in exchange(vm, 'setime 25 01 01 01 02 03')
    assert b'status 164' in exchange(vm, 'reboot')
    exchange(vm, 'exit')
    assert b'April 1, 2025' in exchange(vm, 'date')
    assert b'28/02/29 12:34' in exchange(vm, 'setime 28 02 29 12 34 00')
    reboot(link)
    boot = link.wait(b'q9$ ', 30)
    assert b'Q9USB1?' in boot and b'Q9-OS/x86 q9sh ready' in boot, boot
    assert b'February 29, 2028 12:34' in exchange(vm, 'date')
    assert b'usbtest' not in exchange(vm, 'dir /dd')


def test(image, memory, work, graphics=True):
    args = ['qemu-system-i386', '-machine', 'pc', '-m', str(memory), '-usb',
            '-rtc', 'base=2025-04-01T01:02:03',
            '-drive', f'if=none,id=stick,format=raw,readonly=on,file={image}',
            '-device', 'usb-storage,drive=stick,bootindex=1',
            '-qmp', f'unix:{work}/monitor,server=on,wait=off',
            '-display', 'none', '-monitor', 'none', '-serial', 'stdio']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            startup = exchange(vm)
            assert b'Q9-OS/x86 q9sh ready' in startup, startup
            # SeaBIOS on 'pc' reserves the PCI hole above 3 GiB for
            # large guests. Account for the bootstrap and firmware below it.
            match = re.search(rb'memory: (\d+) KiB RAM', startup)
            assert match, startup
            kib = int(match[1])
            limit = min(memory, 3072) * 1024
            assert limit - 8192 < kib < limit, (memory, kib)
            local_console(vm, work, graphics)
            check_paths(lambda cmd, success=True: exchange(vm, cmd).decode(), '/t0', '/r0')
            devices = exchange(vm, 'devs')
            assert b'/t0' in devices and b'/term' in devices and b'/w2 ' not in devices, devices
            if graphics:
                exchange(vm, 'iniz w2')
                assert re.search(rb'/w2 +scpc +scf +0 +0 +1 +Active', exchange(vm, 'devs'))
                exchange(vm, 'deiniz w2')
                assert b'/w2 ' not in exchange(vm, 'devs')
            modules = exchange(vm, 'mdir -u')
            assert b'rbram' in modules and b'rbata' not in modules, modules
            assert b'confont' not in modules
            assert b'console.fnt' in exchange(vm, 'dir /dd/SYS/FONTS')
            assert b'merge /dd/SYS/FONTS/console.fnt >/term' in exchange(vm, 'list /dd/startup')
            for name in (b'scpc', b'winman'):
                assert modules.splitlines().count(name) == 1, modules
            memory_info = exchange(vm, 'mfree -e')
            assert b'Current total free RAM:' in memory_info, memory_info
            regions = re.findall(rb'\$([0-9a-fA-F]{8}) +\$([0-9a-fA-F]{8})', memory_info)
            assert regions, memory_info
            ends = [int(a, 16) + int(n, 16) for a, n in regions]
            assert (limit - 8192) * 1024 < max(ends) <= limit * 1024, ends
            assert b'usbtest' not in exchange(vm, 'dir /dd')
            exchange(vm, 'echo RAM_DISK_OK >/dd/usbtest')
            result = exchange(vm, 'list /dd/usbtest')
            assert b'RAM_DISK_OK' in result, result
            exchange(vm, 'chd /dd/CMDS')
            exchange(vm, 'chd ..')
            assert b'RAM_DISK_OK' in exchange(vm, 'list usbtest')
            result = exchange(vm, 'echo PIPE_OK | /dd/CMDS/echo -z')
            assert result.count(b'PIPE_OK') == 2, result
            serial_console(vm)
            video = 'VBE' if graphics else 'VGA'
            print(f'PASS {memory} MiB: USB BIOS boot, COM1, {video}, keyboard, scroll, startup, mdir, mfree, RAM disk, bursts, guest denial, RTC persistence, reboot')
        finally:
            vm.terminate()


if __name__ == '__main__':
    image = Path(sys.argv[1])
    for size in (64, 512, 4096):
        with tempfile.TemporaryDirectory(dir="/tmp") as directory:
            test(image, size, Path(directory), image.read_bytes()[17360:17364] == b'QFB1')
    # Emulate the old text-only bank manifest on a VBE-capable machine.
    with tempfile.TemporaryDirectory(dir="/tmp") as directory:
        legacy = bytearray(image.read_bytes())
        for start in (16384, 20480):
            legacy[start+976:start+980] = bytes(4)
            crc = zlib.crc32(legacy[start:start+1020])
            legacy[start+1020:start+1024] = crc.to_bytes(4, 'little')
        path = Path(directory) / "legacy.img"
        path.write_bytes(legacy)
        test(path, 64, Path(directory), False)
