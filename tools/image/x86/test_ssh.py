"""Test the x86 SSH server with disposable keys and loopback-only forwarding."""
import base64
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import q9ssh
from common.serial_link import Link
from live_disk import live_disk
from common.extract_rbf_file import Rbf
from test_usb import exchange


def ec_der(key):
    # Apple's LibreSSL can return success with empty output for this conversion.
    brew = Path('/opt/homebrew/opt/openssl@3/bin/openssl')
    openssl = os.environ.get('Q9_OPENSSL') or (str(brew) if brew.is_file() else 'openssl')
    der = subprocess.check_output([openssl, 'ec', '-param_enc', 'named_curve',
                                  '-in', key, '-outform', 'DER'])
    if not der:
        raise ValueError('OpenSSL did not produce a DER host key. Set Q9_OPENSSL to OpenSSL 3.')
    return der


def fixture_files(work):
    for name in ('host', 'q9-dell'):
        subprocess.run(['ssh-keygen', '-q', '-t', 'ecdsa', '-b', '256', '-m', 'PEM',
                        '-N', '', '-C', 'fixture', '-f', work/name], check=True)
    host = ec_der(work/'host')
    (work/'q9-dell.known_hosts').write_bytes(b'q9-dell '+(work/'host.pub').read_bytes())
    files = {}
    files['SYS/sshhost.der'] = host
    files['files/sample'] = b'Q9 test file\r'
    files['SYS/sshuser.bin'] = base64.b64decode((work/'q9-dell.pub').read_bytes().split()[1])
    return files


def provision(source, work):
    for name in ('q9boot', 'q9boot.elf', 'cfg/rbram', 'rbata/rbata'):
        (work/name).parent.mkdir(exist_ok=True)
        shutil.copyfile(source/name, work/name)
    disk = Rbf(source/'disk.img')
    files = {name: disk.read_path('/dd/'+name)
             for name in ('startup', 'SYS/motd', 'SYS/FONTS/console.fnt')}
    files.update(fixture_files(work))
    for path in (source/'cmds').iterdir():
        if path.is_file() and path.name.isalnum() and path.name not in ('sysgo', 'netstart'):
            files['CMDS/'+path.name] = disk.read_path('/dd/CMDS/'+path.name)
    if '--modules' in sys.argv:
        from stage_network import stage
        target = work/'volume'
        procedure = stage(source, target)
        shutil.copyfile(target/'q9boot', work/'q9boot')
        for path in target.rglob('*'):
            if path.is_file():
                files[path.relative_to(target).as_posix()] = path.read_bytes()
        files['startup'] = procedure + files['startup']
    live_disk(work, files)


def sessions(work, entropy, link, port):
    for mode in ('shell', 'exec', 'copy'):
        link.send(b'q9ssh\r')
        link.wait(b'SSH ready for one connection', 15)
        time.sleep(.5)
        extra = [work/'copy', '/dd/files/sample', True] if mode == 'copy' else []
        cmd = q9ssh.command('127.0.0.1', work/'q9-dell', *extra)
        cmd[cmd.index('Port=2222')] = 'Port='+str(port)
        if mode == 'shell':
            result = q9ssh.authenticated_prompt(cmd)
        else:
            if mode == 'exec':
                cmd += ['echo', 'Q9EXEC']
            client = subprocess.run(cmd, capture_output=True, timeout=25)
            result = client.returncode
            if mode == 'exec':
                assert client.stdout.strip() == b'Q9EXEC', (client.returncode, client.stdout[:120])
            else:
                assert (work/'copy').read_bytes() == b'Q9 test file\r'
        status = link.wait(b'q9$ ', 15)
        if entropy == '-':
            assert result and b'entropy device' in status
            return
        assert result == 0, (mode, status[:200])


def check(work, entropy):
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    args = ['qemu-system-i386', '-cpu', 'max,'+entropy+'rdrand', '-machine', 'pc',
            '-m', '128', '-usb', '-drive',
            f'if=none,id=stick,format=raw,readonly=on,file={work}/q9-usb.img',
            '-device', 'usb-storage,drive=stick,bootindex=1', '-display', 'none',
            '-monitor', 'none', '-serial', 'stdio', '-nic',
            f'user,model=e1000,restrict=on,hostfwd=tcp:127.0.0.1:{port}-:2222', '-no-reboot']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            boot = exchange(vm)
            assert b'Q9-OS/x86 0.1' in boot and b'RDRAND' not in boot
            time.sleep(3)
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            sessions(work, entropy, link, port)
        finally:
            vm.terminate()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        provision(Path(sys.argv[1]), work)
        check(work, '-')
        check(work, '+')
        print('Passed entropy refusal, shell, exec and SCP')
