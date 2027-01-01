"""Boot the x86-64 Q9 disk with an opt-in Bluetooth device fixture."""
from pathlib import Path
import os
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time

repo = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(repo / name) for name in ('packaging', 'tools/image/x86')]
from release import fat
from test_q9_volume import prepare, START
from test_usb import exchange
from q9_qmp import qmp

out = Path(sys.argv[1]).resolve()
root = out / 'rootfs/Q9X64'
files = {p.relative_to(root.parent).as_posix(): p.read_bytes()
         for p in root.rglob('*') if p.is_file()}
assert 'Q9X64/MODULES/btmock' in files and 'Q9X64/CMDS/btserve' in files

with tempfile.TemporaryDirectory(prefix='q9-bt-ioman-', dir='/tmp') as directory:
    work = Path(directory)
    image = fat(files, work)
    disk = work / 'disk.raw'
    prepare(disk)
    with image.open('rb') as src, disk.open('r+b') as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], 'little') * 512)
        dst.seek(START * 512)
        shutil.copyfileobj(src, dst)
    cmd = ['qemu-system-x86_64', '-cpu', 'max', '-m', '2048', '-usb',
           '-drive', f'file={out}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
           '-device', 'usb-storage,drive=u,bootindex=1', '-nodefaults',
           '-device', 'ich9-ahci,id=sata', '-display', 'none', '-serial', 'stdio',
           '-drive', f'file={disk},if=none,id=d,format=raw',
           '-device', 'ide-hd,drive=d,bus=sata.0', '-nic', 'none', '-no-reboot']
    keyboard = '--usb-keyboard' in sys.argv[2:]
    if keyboard:
        monitor = work / 'qmp'
        cmd += ['-qmp', f'unix:{monitor},server=on,wait=off', '-device', 'VGA',
                '-device', 'usb-hub,bus=usb-bus.0,port=2',
                '-device', 'usb-kbd,bus=usb-bus.0,port=2.1']
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            startup = exchange(vm, timeout=45)
            ready = b'Bluetooth service ready'
            deadline = time.monotonic() + 3
            while ready not in startup and time.monotonic() < deadline:
                if not select.select([vm.stdout], [], [], max(0, deadline - time.monotonic()))[0]:
                    break
                chunk = os.read(vm.stdout.fileno(), 4096)
                if not chunk:
                    break
                startup += chunk
            assert ready in startup, startup
            time.sleep(0.4)
            devices = exchange(vm, 'devs')
            assert b'/bt0' in devices and b'btfm' in devices, devices
            for _ in range(2):
                reply = exchange(vm, 'btserve')
                assert ready in reply, reply
            assert b'q9$ ' in exchange(vm, 'echo control-alive')
            if keyboard:
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(5)
                    sock.connect(str(monitor))
                    with sock.makefile('rwb') as stream:
                        execute = qmp(stream)
                        for key in ('e', 'c', 'h', 'o', 'spc', 'u', 'h', 'c', 'i', 'ret'):
                            execute('send-key', keys=[{'type': 'qcode', 'data': key}], **{'hold-time': 60})
                            time.sleep(0.12)
                response = exchange(vm, timeout=10)
                assert b'echo uhci' in response and b'\nuhci\n' in response, response
                print('PASS native Q9 accepts keyboard input on UHCI behind a hub')
        finally:
            vm.terminate()
            vm.wait(timeout=10)
print('PASS x86-64 QEMU sysgo, btserve, shared IOMan, and worker path reopen')
