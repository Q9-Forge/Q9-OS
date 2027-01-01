"""Run the Studio broker against Q9's real SSH server and RAM mailbox."""

from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

repo = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(repo / folder) for folder in ('packaging', 'tools/image/x86', 'tools/image')]
from release import fat
from q9ssh import command
from studio_bt_unlock import get_state, pinned_account, send_key, QUEUED, WAITING
from test_q9_volume import prepare, START
from test_ssh import fixture_files
from test_usb import exchange
from common.serial_link import Link


def boot(out, disk, port):
    return subprocess.Popen(
        ['qemu-system-x86_64', '-cpu', 'max,+rdrand', '-m', '2048', '-usb',
         '-drive', f'file={out}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
         '-device', 'usb-storage,drive=u,bootindex=1', '-nodefaults',
         '-device', 'ich9-ahci,id=sata', '-display', 'none', '-serial', 'stdio',
         '-drive', f'file={disk},if=none,id=d,format=raw,snapshot=on',
         '-device', 'ide-hd,drive=d,bus=sata.0',
         '-nic', f'user,model=e1000,restrict=on,hostfwd=tcp:127.0.0.1:{port}-:2222',
         '-no-reboot'], stdin=subprocess.PIPE, stdout=subprocess.PIPE)


def check(out, disk, work, port, index):
    identity = work / 'q9-dell'
    ssh = command('127.0.0.1', identity)
    ssh[ssh.index('Port=2222')] = 'Port=' + str(port)
    helper = work / 'test-keychain'
    helper.write_text('#!/usr/bin/env python3\nimport os\nos.write(1, bytes(i ^ 0x5a for i in range(32)))\n')
    helper.chmod(0o700)
    with boot(out, disk, port) as vm:
        try:
            exchange(vm, timeout=45)
            exchange(vm, 'netstat')
            entries = exchange(vm, 'dir -e /dd/SYS')
            assert b'sshhost.der' in entries.lower(), entries
            assert b'Q9 test file' in exchange(vm, 'list /dd/files/sample')
            response = exchange(vm, 'q9ssh daemon &')
            if b'SSH service ready' not in response:
                link = Link(vm.stdout.fileno(), vm.stdin.fileno())
                link.wait(b'SSH service ready', 15)
            deadline = time.monotonic() + 15
            while True:
                try:
                    assert get_state(ssh) == WAITING
                    break
                except ValueError:
                    if time.monotonic() > deadline:
                        raise
                    time.sleep(.2)
            time.sleep(1)
            assert send_key(ssh, helper, pinned_account(identity)) == QUEUED
            time.sleep(1)
            assert send_key(ssh, work / 'must-not-run', pinned_account(identity)) == QUEUED
            time.sleep(1)
            assert get_state(ssh) == QUEUED
            assert b'PASS vault key consumed once' in exchange(vm, 'btkeytest')
            assert get_state(ssh) == WAITING
            time.sleep(1)
            console = subprocess.run([*ssh, 'echo console-ok'], capture_output=True, timeout=15)
            assert console.returncode == 0 and console.stdout.strip() == b'console-ok', console.returncode
            print(f'PASS native SSH unlock and one-time RAM key delivery, boot {index}', flush=True)
        finally:
            vm.terminate()
            vm.wait(timeout=10)


def main(out):
    with tempfile.TemporaryDirectory(prefix='q9-studio-unlock-', dir='/tmp') as folder:
        work = Path(folder)
        root = out / 'rootfs/Q9X64'
        files = {p.relative_to(root.parent).as_posix(): p.read_bytes()
                 for p in root.rglob('*') if p.is_file()}
        files.pop('Q9X64/CMDS/btserve', None)
        files.update({'Q9X64/' + name: data for name, data in fixture_files(work).items()})
        files['Q9X64/SYS/sshkeys'] = (work / 'q9-dell.pub').read_bytes().strip() + b'\r'
        image = fat(files, work)
        disk = work / 'disk.raw'
        prepare(disk)
        with image.open('rb') as src, disk.open('r+b') as dst:
            src.seek(int.from_bytes(src.read(512)[454:458], 'little') * 512)
            dst.seek(START * 512)
            shutil.copyfileobj(src, dst)
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 0))
            port = sock.getsockname()[1]
        for index in (1, 2):
            check(out, disk, work, port, index)


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve())
