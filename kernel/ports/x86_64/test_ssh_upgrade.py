"""Boot a base disk build over a previously SSH-enabled tree, with temporary keys."""
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'packaging'))
from release import fat
from test_q9_volume import prepare, START
from test_ssh import fixture_files, sessions, Link
from test_usb import exchange, qmp
import q9ssh


def test(base, previous, work, alternate=None):
    files = {}
    for build in (previous, base):
        root = build/'rootfs/Q9X64'
        for path in root.rglob('*'):
            if path.is_file():
                name = path.relative_to(root).as_posix()
                if name == 'startup' and build == base:
                    continue
                files['Q9X64/'+name] = path.read_bytes()
    assert 'Q9X64/CMDS/q9ssh' in files
    assert not (base/'rootfs/Q9X64/CMDS/q9ssh').exists()
    files.update({'Q9X64/'+k:v for k,v in fixture_files(work).items()})
    image = fat(files, work)
    disk = work/'disk.raw'
    prepare(disk)
    with image.open('rb') as src, disk.open('r+b') as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], 'little')*512)
        dst.seek(START*512)
        shutil.copyfileobj(src, dst)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    args = ['qemu-system-x86_64', '-cpu', 'max,+rdrand', '-m', '512', '-usb',
            '-drive', f'file={base}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
            '-device', 'usb-storage,drive=u,bootindex=1', '-nodefaults',
            '-device', 'ich9-ahci,id=sata', '-display', 'none', '-serial', 'stdio',
            '-drive', f'file={disk},if=none,id=d,format=raw', '-device', 'ide-hd,drive=d,bus=sata.0',
            '-nic', f'user,model=e1000,restrict=on,hostfwd=tcp:127.0.0.1:{port}-:2222',
            '-audiodev', 'none,id=a', '-device', 'intel-hda',
            '-device', 'hda-duplex,audiodev=a', '-no-reboot']
    monitor = work/'monitor'
    args += ['-qmp', f'unix:{monitor},server=on,wait=off']
    builds = [base]
    if alternate:
        assert (alternate/'modules/kernel.mod').stat().st_size != (base/'modules/kernel.mod').stat().st_size
        builds += [alternate, base]
    for index, build in enumerate(builds):
        with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
            try:
                boot = exchange(vm, timeout=45)
                assert b'x86-64 0.2' in boot and b'Q9Boot:' not in boot, boot
                # Verify executing bytes independently of the on-disk filename.
                kernel = (build/'modules/kernel.mod').read_bytes()
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.connect(str(monitor))
                    with sock.makefile('rwb') as stream:
                        qmp(stream)('pmemsave', val=0x400000, size=len(kernel),
                                    filename=str(work/'running'))
                assert (work/'running').read_bytes() == kernel
                print('PASS running kernel', len(kernel), flush=True)
                assert b'sctty' in exchange(vm, 'mdir')
                link = Link(vm.stdout.fileno(), vm.stdin.fileno())
                if index == 0:
                    sessions(work, '+', link, port)
                    print('PASS preserved SSH shell, exec and SCP after base upgrade', flush=True)
                if index + 1 < len(builds):
                    link.send(b'q9ssh\r')
                    link.wait(b'SSH ready for one connection', 15)
                    time.sleep(.5)
                    cmd = q9ssh.command('127.0.0.1', work/'q9-dell', builds[index+1]/'q9boot')
                    cmd[cmd.index('Port=2222')] = 'Port='+str(port)
                    subprocess.run(cmd, check=True, timeout=120)
                    link.wait(b'q9$ ', 15)
            finally:
                vm.kill()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        test(Path(sys.argv[1]), Path(sys.argv[2]), Path(folder), Path(sys.argv[3]) if len(sys.argv)>3 else None)
