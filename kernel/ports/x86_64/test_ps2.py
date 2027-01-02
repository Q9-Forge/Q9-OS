"""Verify PS/2 keyboard input with and without a USB keyboard in QEMU."""

import argparse
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from test_disk import START, exchange, fat, prepare

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools/image/common'))
from q9_qmp import qmp


def verify(build, work):
    root = build / 'rootfs'
    files = {p.relative_to(root).as_posix(): p.read_bytes()
             for p in (root / 'Q9X64').rglob('*') if p.is_file()}
    assert 'Q9X64/CMDS/setkey' in files, 'The test needs the setkey command'
    disk = work / 'disk.raw'
    prepare(disk)
    with fat(files, work).open('rb') as source, disk.open('r+b') as target:
        partition = int.from_bytes(source.read(512)[454:458], 'little')
        source.seek(partition * 512)
        target.seek(START * 512)
        shutil.copyfileobj(source, target)

    for mixed in (False, True):
        monitor = work / ('mixed' if mixed else 'ps2')
        args = ['qemu-system-x86_64', '-cpu', 'max', '-m', '1024', '-nodefaults',
                '-device', 'VGA', '-usb',
                '-drive', f'file={build}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
                '-device', 'usb-storage,drive=u,bootindex=1', '-device', 'ich9-ahci,id=sata',
                '-drive', f'file={disk},if=none,id=d,format=raw,snapshot=on',
                '-device', 'ide-hd,drive=d,bus=sata.0', '-nic', 'none',
                '-qmp', f'unix:{monitor},server,nowait', '-display', 'none',
                '-serial', 'stdio', '-no-reboot']
        if mixed:
            args += ['-device', 'qemu-xhci,id=xhci', '-device', 'usb-mouse,bus=xhci.0']
        with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
            try:
                boot = exchange(vm, timeout=60)
                assert b'Q9-OS/x86-64' in boot, boot
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(10)
                    sock.connect(str(monitor))
                    with sock.makefile('rwb') as stream:
                        run = qmp(stream)

                        def echo(*keys):
                            for key in ('e', 'c', 'h', 'o', 'spc', *keys, 'ret'):
                                run('send-key', keys=[dict(type='qcode', data=code)
                                                     for code in key.split('+')],
                                    **{'hold-time': 50})
                                time.sleep(.10)
                            return exchange(vm, timeout=15)

                        response = echo('shift+y', 'x', 'backspace', 'z')
                        assert b'\nYz\n' in response, response
                        if mixed:
                            run('device_add', driver='usb-kbd', bus='xhci.0', id='test-kbd')
                            time.sleep(1)
                            # USB uses the selected layout. PS/2 still decodes US Set 1.
                            de = exchange(vm, 'setkey de')
                            assert b'Keyboard layout: de' in de, de
                            response = echo('y', 'z')
                            assert b'\nzy\n' in response, response
                            run('device_del', id='test-kbd')
                            time.sleep(1)
                            response = echo('y', 'z')
                            assert b'\nyz\n' in response, response
            finally:
                vm.terminate()
        print('PASS PS/2 with USB hotplug and fallback' if mixed else 'PASS PS/2 alone', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='q9-ps2-', dir='/tmp') as directory:
        verify(args.build.resolve(), Path(directory))
