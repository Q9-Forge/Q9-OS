"""Exercise the Zero's DWC2 host via a virtual OTG hub and real HID reports."""
import os
from pathlib import Path
import selectors
import socket
import subprocess
import sys
import tempfile
import time
import zlib

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2] / 'tools/image/common'))
sys.path.insert(0, str(here.parents[1] / "tests"))
from fat_fixture import disk_image, first, fragmented_image
from q9_qmp import qmp, mouse_controls


def exercise(vm, execute, expect, image):
    def command(line, expected=b''):
        vm.stdin.write(line.encode() + b'\r')
        vm.stdin.flush()
        reply = expect(vm, b'zero> ')
        assert expected in reply and b'Invalid window' not in reply, reply
        return reply

    def window(args, expected=b''):
        return command('window ' + args, expected)

    def key(keys):
        execute('human-monitor-command', **{'command-line': 'sendkey ' + keys})
        time.sleep(.16)

    move, button = mouse_controls(execute, window)
    expect(vm, b'zero> ')
    for _ in range(20):
        if b'HID interfaces 2' in command('status'):
            break
        time.sleep(.15)
    else:
        raise AssertionError('HID enumeration failed')
    for k in ('p', 'i', 'c', 'ret'):
        key(k)
    assert b'ARM32 PIC PASS' in expect(vm, b'zero> ')
    command('sdinfo', f'{len(image)} bytes CRC32 {zlib.crc32(image):08x}'.encode())
    print('PASS fragmented FAT32 read via sdpi')
    command('wgrid')
    key('ctrl-right')
    command('status', b'WinMan /w2')
    key('alt-f1')
    command('status', b'WinMan /w1')
    window('/w2 40 16 32 16')
    window('/w2 select')
    window('/w2 size', b'30 x 14')
    window('/w1 mouse', b'Mouse 480,384')
    move(92, 90, b'Mouse 572,474')
    move(0, 30, b'Mouse 572,504')
    button(True)
    move(32, 32, b'Mouse 604,536 buttons 1')
    button(False)
    window('/w2 size', b'34 x 16')
    execute('device_del', id='mouse')
    time.sleep(.5)
    window('/w1 mouse', b'No mouse connected')
    execute('device_add', driver='usb-mouse', port='1.2', id='replacement')
    time.sleep(.8)
    window('/w1 mouse', b'Mouse 512,384')
    print('PASS DWC2 hub, keyboard commands, focus, pointer, resize and hotplug')


def expect(vm, marker):
    data = bytearray()
    end = time.monotonic() + 6
    with selectors.DefaultSelector() as selector:
        selector.register(vm.stdout, selectors.EVENT_READ)
        while marker not in data:
            if not selector.select(max(0, end - time.monotonic())):
                raise RuntimeError(f'missing {marker!r} after {data!r}')
            chunk = os.read(vm.stdout.fileno(), 4096)
            if not chunk or time.monotonic() > end:
                raise RuntimeError(f'boot interrupted after {data!r}')
            data.extend(chunk)
    print(data.decode(errors='replace'), end='')
    return data


def boot(work, exercise, *, snapshot=True):
    args = ['qemu-system-arm', '-M', 'raspi0', '-display', 'none', '-serial', 'stdio',
            '-drive', f'if=sd,file={work}/sd.img,format=raw,snapshot={"on" if snapshot else "off"}',
            '-kernel', str(work/'kernel.elf'), '-qmp', f'unix:{work}/qmp,server=on,wait=off',
            '-device', 'usb-hub,port=1', '-device', 'usb-kbd,port=1.1',
            '-device', 'usb-mouse,id=mouse,port=1.2']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as vm:
        try:
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(5)
                for _ in range(100):
                    if (work/'qmp').exists():
                        break
                    time.sleep(.02)
                sock.connect(str(work/'qmp'))
                with sock.makefile('rwb') as stream:
                    exercise(vm, qmp(stream))
        finally:
            vm.terminate()
            vm.communicate(timeout=3)


def check_shell(vm, execute, expect):
    startup = expect(vm, b'q9$ ')
    assert b'Q9 Pi Zero ready' in startup and b'q9sh ready' in startup
    assert b'USB hubs ' in startup and b' keyboards ' in startup

    def command(line, marker=b''):
        vm.stdin.write(line+b'\r')
        vm.stdin.flush()
        data = expect(vm, b'q9$ ')
        assert marker in data and b' - error ' not in data, data
        return data

    for _ in range(60):
        if b'Mouse ' in command(b'window /w1 mouse'):
            break
        time.sleep(.15)
    else:
        raise AssertionError('USB hub did not enumerate at the shell')
    for key in ('m','d','i','r','ret'):
        execute('human-monitor-command', **{'command-line': 'sendkey '+key})
        time.sleep(.16)
    reply = expect(vm,b'q9$ ')
    assert b'Module Directory' in reply and b'ioman' in reply and b'fatfm' in reply
    command(b'mfree',b'Current total free RAM')
    command(b'procs',b'sysgo')
    command(b'dir /dd',b'SCRIPTS')
    command(b'gplist',b'8 buffers')
    command(b'wgrid',b'Window 1')
    command(b'window /w2 size',b'62 x 22')
    command(b'devs',b'/w4')
    command(b'wstack',b'Back window')
    execute('human-monitor-command', **{'command-line':'sendkey alt-f1'})
    time.sleep(.3)
    command(b'window /w3 size',b'78 x 30')
    print('PASS ARM32 SD startup, Q9 shell, USB keyboard, tools and windows')


def check_hid(expect, image, root):
    with tempfile.TemporaryDirectory(dir='/tmp') as directory:
        work = Path(directory)
        subprocess.run(['sh', 'build.sh'], cwd=here, check=True,
                       env=dict(os.environ, Q9_TEST_USB_HOST='1', Q9_ARM32_OUT=directory))
        with (work/'sd.img').open('wb') as disk:
            disk.write(fragmented_image(b'Q9ZERO  IMG', image))
            disk.truncate(4 << 30)  # sparse SDHC
        boot(work, lambda vm, execute: exercise(vm, execute, expect, image))
        damaged = bytearray((root/'q9boot.a32').read_bytes())
        damaged[-6] ^= 1
        with (work/'sd.img').open('wb') as disk:
            disk.write(fragmented_image(b'Q9BOOT  A32', damaged))
            disk.truncate(4 << 30)
        def rejected(vm, execute):
            assert b'Rejected ARM32 bootfile' in expect(vm, b'zero> ')
            print('PASS corrupt SD group falls back to monitor')
        boot(work, rejected)
        with (work/'sd.img').open('wb') as disk:
            disk.write(disk_image())
            disk.truncate(4 << 30)
        subprocess.run(['mcopy','-s','-i',f'{work}/sd.img@@{first*512}',*sorted(root.iterdir()),'::/'],
                       check=True, env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
        boot(work, lambda vm, execute: check_shell(vm,execute,expect))
