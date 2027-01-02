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
from resident_integrity import resident_snapshot, assert_resident_unchanged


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
    sdinfo = command('sdinfo', f'{len(image)} bytes CRC32 {zlib.crc32(image):08x}'.encode())
    assert b'probing SDHOST' in sdinfo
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


def expect(vm, marker, timeout=6):
    data = bytearray()
    end = time.monotonic() + timeout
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


def boot(work, exercise, *, snapshot=True, adapter=None, loader='kernel.elf'):
    args = ['qemu-system-arm', '-M', 'raspi0', '-display', 'none', '-serial', 'stdio',
            '-drive', f'if=sd,file={work}/sd.img,format=raw,snapshot={"on" if snapshot else "off"}',
            '-kernel', str(work/loader), '-qmp', f'unix:{work}/qmp,server=on,wait=off',
            '-device', 'usb-hub,port=1', '-device', 'usb-kbd,port=1.1',
            '-device', 'usb-mouse,id=mouse,port=1.2']
    if adapter is not None:
        args += ['-chardev', f'socket,id=bridge,fd={adapter.fileno()}',
                 '-device', 'usb-serial,chardev=bridge,port=1.3,always-plugged=on']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          pass_fds=() if adapter is None else (adapter.fileno(),),
                          stderr=subprocess.STDOUT) as vm:
        try:
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(5)
                # QEMU can create the Unix socket before it starts listening.
                for attempt in range(100):
                    try:
                        sock.connect(str(work/'qmp'))
                        break
                    except (FileNotFoundError, ConnectionRefusedError):
                        if vm.poll() is not None or attempt==99:
                            raise
                        time.sleep(.02)
                with sock.makefile('rwb') as stream:
                    exercise(vm, qmp(stream))
        finally:
            vm.terminate()
            vm.communicate(timeout=3)
            (work/'qmp').unlink(missing_ok=True)


def check_shell(vm, execute, expect):
    startup = expect(vm, b'q9$ ')
    assert b'Q9-OS/Pi Zero 0.2' in startup
    assert b'ARM32 /q9boot:' in startup and b'Raspberry Pi Disk' in startup
    # QEMU models the plain Zero. No radio must be a normal boot path.
    assert b'SDHOST: /dd mounted' in startup
    assert b'Wi-Fi: no Zero W binding' in startup
    assert b'USB hubs ' in startup and b' keyboards ' in startup

    def command(line, marker=b''):
        vm.stdin.write(line+b'\r')
        vm.stdin.flush()
        data = expect(vm, b'q9$ ')
        assert marker in data and b' - Error #' not in data, data
        return data

    def run(line):
        return command(line.encode())
    module_before = resident_snapshot(run, transient_mdir=True)

    for _ in range(60):
        if b'Mouse ' in command(b'window /w1 mouse'):
            break
        time.sleep(.15)
    else:
        raise AssertionError('USB hub did not enumerate at the shell')
    for key in ('m','d','x','backspace','i','r','ret'):
        execute('human-monitor-command', **{'command-line': 'sendkey '+key})
        time.sleep(.16)
    reply = expect(vm,b'q9$ ')
    assert b'kernel    sdpi' in reply
    assert b'Module Directory' in reply and b'ioman' in reply and b'fatfm' in reply
    assert b'mdx\b \bir' in reply and reply.count(b'q9$ ') == 1, reply
    for typed, result in [(b'echo axb\x02\x08', b'ab'),
                          (b'echo axb\x02\x02\x04', b'ab'),
                          (b'echo ac\x02b', b'abc'),
                          (b'echo '+b'a'*70+b'x\x7fZ', b'a'*70+b'Z')]:
        reply = command(typed, b'\r\n'+result+b'\r\n')
        assert reply.count(b'q9$ ') == 1 and b'\x1b[K' not in reply, reply
    header = command(b'ident -m kernel',b'Sys mod, ARM32 obj')
    assert b'Good CRC' in header and b'Good parity' in header
    assert b'Edition:         $2 #2' in header, header
    command(b'ident /dd/CMDS/ping', b'Good CRC')
    command(b'ping', b'Network unavailable')
    command(b'ping invalid', b'Host lookup failed')
    command(b'ping too many', b'Usage: ping')
    command(b'wget invalid', b'Usage: wget')
    command(b'ident -m reboot', b'Good CRC')
    command(b'reboot invalid', b'(reboot) ended with status 225')
    stream = command(b'ident -q /dd/q9boot', b'kernel')
    assert b'?' not in stream and b'q9sh' in stream
    for name in (b'wifipi', b'netip', b'ping', b'netcheck'):
        assert name not in stream
    command(b'echo sdhost-ok >/dd/sdtest')
    command(b'list /dd/sdtest', b'sdhost-ok')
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

    module_after = resident_snapshot(run, transient_mdir=True)
    assert_resident_unchanged(module_before, module_after)
    print(f'PASS all {len(module_after)} checked resident module CRCs after ARM32 desktop exercises')


def check_hid(expect, image, root, uart_boot=None, hub_boot=None):
    with tempfile.TemporaryDirectory(dir='/tmp') as directory:
        work = Path(directory)
        subprocess.run(['sh', 'build.sh'], cwd=here, check=True,
                       env=dict(os.environ, Q9_TEST_USB_HOST='1', Q9_ARM32_OUT=directory))
        with (work/'sd.img').open('wb') as disk:
            disk.write(fragmented_image(b'Q9ZERO  IMG', image))
            disk.truncate(4 << 30)  # sparse SDHC
        boot(work, lambda vm, execute: exercise(vm, execute, expect, image))
        from q9build.module_format import seal
        stream = bytearray((work/'q9boot').read_bytes())
        kernel = (work/'kernel.mod').read_bytes()
        assert stream.startswith(kernel)
        # Distinguish the executing SD image from the firmware rescue copy.
        banner = b'Q9-OS/ARM32 Raspberry Pi Zero'
        assert banner in kernel
        stream[:len(kernel)] = kernel.replace(banner, banner[:-4]+b'Disk')
        stream[22:24] = (2).to_bytes(2,'little')
        stream[:len(kernel)] = seal(stream[:len(kernel)])
        prefix = os.environ.get('Q9_DD_SUBDIR','')
        dest = '::/'+(prefix+'/' if prefix else '')
        disk = work/'sd.img'
        with disk.open('wb') as f:
            f.write(disk_image())
            f.truncate(4 << 30)
        def copy(files, location):
            subprocess.run(['mcopy','-o','-s','-i',f'{disk}@@{first*512}',*files,location],
                           check=True, env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
        copy(sorted(root.iterdir()),'::/')
        def install(data, name='q9boot'):
            (work/name).write_bytes(data)
            copy([work/name],dest)
        def rejected(vm, execute):
            assert b'Rejected ARM32 bootfile' in expect(vm, b'zero> ')
        for pos in (len(kernel)-6, len(stream)-6):
            damaged = stream.copy()
            damaged[pos] ^= 1
            install(damaged)
            boot(work, rejected)
        print('PASS damaged kernel or trailing module falls back to monitor')
        def backup(vm, execute):
            assert b'ARM32 /q9boot.old:' in expect(vm,b'q9$ ')
        install(stream,'q9boot.old')
        boot(work,backup)
        install(stream)
        if hub_boot:
            sender, adapter = socket.socketpair()
            with sender, adapter:
                boot(work, lambda vm, execute: hub_boot(vm, sender), adapter=adapter)
        if uart_boot:
            boot(work, uart_boot)
        boot(work, lambda vm, execute: check_shell(vm,execute,expect))
