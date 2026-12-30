"""Test native PC SSH with disposable keys and a temporary Q9 partition."""
import base64
import hashlib
import time
import socket
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools/image/x86'))
from test_ssh import fixture_files, sessions
from test_q9_volume import GUID, machine, prepare
from test_usb import exchange
from sync_dd import Link, sync


LONG = b''.join(b'%05d the quick brown fox jumps over the lazy dog\r' % i for i in range(1200))
LONG_COPIES = 40    # more than the 2 MiB window of the client


def seed(work, disk, image, out, port):
    prepare(disk)
    files = fixture_files(work)
    files['SYS/sshclient.der'] = subprocess.check_output(
        ['openssl', 'ec', '-param_enc', 'named_curve', '-in', work/'q9-dell', '-outform', 'DER'],
        stderr=subprocess.DEVNULL)
    host = base64.b64decode((work/'host.pub').read_bytes().split()[1])
    pin = base64.b64encode(hashlib.sha256(host).digest()).rstrip(b'=')
    # The client sees the host loopback through QEMU's virtual gateway.
    files['SYS/sshconfig'] = b'peer 10.0.2.2 %d q9 SHA256:%s key\r' % (port, pin)
    files['files/large'] = b'# filler\r'*600
    files['long'] = LONG
    for name in ('q9ssh', 'ssh', 'scp'):
        path = 'CMDS/'+name
        files[path] = (out/'rootfs/DD'/path).read_bytes()
    with machine(disk, image) as vm:
        try:
            exchange(vm)
            assert b'FAT32 mounted' in exchange(vm, 'q9format '+str(GUID))
            sync(Link(vm.stdout.fileno(), vm.stdin.fileno()), list(files.items()))
        finally:
            vm.kill()


def guest(out, disk, entropy, port):
    nic = 'user,model=e1000'
    if port:
        nic += f',restrict=on,hostfwd=tcp:127.0.0.1:{port}-:2222'
    args = ['qemu-system-x86_64', '-cpu', 'max,'+entropy+'rdrand', '-m', '8192',
            '-kernel', out/'shell.elf', '-initrd', out/'q9boot', '-nodefaults',
            '-device', 'ich9-ahci,id=sata', '-display', 'none', '-serial', 'stdio',
            '-drive', f'file={disk},if=none,id=d,format=raw,snapshot=on', '-device', 'ide-hd,drive=d,bus=sata.0',
            '-nic', nic, '-no-reboot']
    return subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE)


def check(out, work, disk, entropy, port):
    with guest(out, disk, entropy, port) as vm:
        try:
            assert b'x86-64 0.2' in exchange(vm)
            assert b'q9ssh' not in exchange(vm, 'mdir').lower()
            for cmd in ('ssh', 'scp'):
                assert b'Usage:' in exchange(vm, cmd)
            for cmd in ('ssh absent', 'scp absent:x y'):
                assert b'Check host alias' in exchange(vm, cmd)
            assert b'Frames RX' in exchange(vm, 'netstat')
            sessions(work, entropy, Link(vm.stdout.fileno(), vm.stdin.fileno()), port)
        finally:
            vm.kill()


def peers(out, disk, port):
    # Separate snapshots prevent a false pass through a shared FAT volume.
    with guest(out, disk, '+', port) as server, guest(out, disk, '+', None) as client:
        try:
            for vm in (server, client):
                exchange(vm)
                exchange(vm, 'netstat')
            remote = Link(server.stdout.fileno(), server.stdin.fileno())
            local = Link(client.stdout.fileno(), client.stdin.fileno())

            def send(command):
                for byte in (command+'\r').encode():
                    local.send(bytes([byte]))
                    time.sleep(.025)

            def connect(command):
                remote.send(b'q9ssh\r')
                remote.wait(b'SSH ready for one connection', 20)
                send(command)
                return local.wait(b'q9$ ', 45)

            for cmd, result in (
                    ('scp peer:/dd/files/sample /dd/files/out', b'13 bytes copied'),
                    ('scp /dd/files/out peer:/dd/files/in', b'13 bytes copied'),
                    ('scp /dd/files/out peer:/dd/files/in', b'Remote open failed')):
                response = connect(cmd)
                assert result in response, response[-160:]
                remote.wait(b'q9$ ', 20)
            assert b'Q9 test file' in exchange(server, 'list /dd/files/in')
            print('PASS Q9 SCP download, upload and exclusive create')
            connect('ssh peer')
            send('mfree -s')
            assert b'Total RAM' in local.wait(b'q9$ ', 20)
            send('exit')
            remote.wait(b'q9$ ', 20)
            print('PASS Q9 SSH client')
        finally:
            client.kill()
            server.kill()


def long_output(out, work, disk, port):
    """A program waits for the terminal, and the terminal for the client."""
    import q9ssh
    with guest(out, disk, '+', port) as vm:
        try:
            exchange(vm)
            exchange(vm, 'netstat')
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            for copies, pause in ((1, 0), (LONG_COPIES, 5)):
                link.send(b'q9ssh\r')
                link.wait(b'SSH ready for one connection', 15)
                time.sleep(.5)
                cmd = q9ssh.command('127.0.0.1', work/'q9-dell')
                cmd[cmd.index('Port=2222')] = 'Port='+str(port)
                cmd += ['list']+['/dd/long']*copies
                with subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE) as client:
                    guard = threading.Timer(120, client.kill)
                    guard.start()
                    time.sleep(pause)
                    begin = time.monotonic()
                    text = client.stdout.read().replace(b'\n', b'')
                    code = client.wait()
                    guard.cancel()
                print(f'{len(text)} of {len(LONG)*copies} bytes, status {code}, {time.monotonic()-begin:.1f} s')
                assert code == 0 and text == LONG*copies
                link.wait(b'q9$ ', 15)
        finally:
            vm.kill()
    print('PASS long output through a slow client is complete')


def unusable_keys(out, work, disk, port):
    """An oversized /dd/SYS/sshkeys still replaces sshuser.bin and admits nobody."""
    import q9ssh
    with guest(out, disk, '+', port) as vm:
        try:
            exchange(vm)
            exchange(vm, 'netstat')
            exchange(vm, 'list /dd/files/large >/dd/SYS/sshkeys')
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            link.send(b'q9ssh\r')
            link.wait(b'SSH ready for one connection', 15)
            time.sleep(.5)
            cmd = q9ssh.command('127.0.0.1', work/'q9-dell')
            cmd[cmd.index('Port=2222')] = 'Port='+str(port)
            client = subprocess.run(cmd+['echo', 'Q9OLD'], capture_output=True, timeout=25)
            assert client.returncode and b'Q9OLD' not in client.stdout, client.stdout[:120]
            assert b'/dd/SYS/sshkeys rejected' in link.wait(b'q9$ ', 15)
        finally:
            vm.kill()
    print('PASS oversized /dd/SYS/sshkeys does not fall back to sshuser.bin')


def ed25519_login(out, work, disk, port):
    """A line in /dd/SYS/sshkeys admits an Ed25519 key and replaces sshuser.bin."""
    import q9ssh
    subprocess.run(['ssh-keygen', '-q', '-t', 'ed25519', '-N', '', '-C', 'ed', '-f', work/'ed'], check=True)
    line = (work/'ed.pub').read_text().strip()
    with guest(out, disk, '+', port) as vm:
        try:
            exchange(vm)
            exchange(vm, 'netstat')
            exchange(vm, 'echo '+line+' >/dd/SYS/sshkeys')
            assert line.split()[1].encode() in exchange(vm, 'list /dd/SYS/sshkeys').replace(b'\n', b'')
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            for key, ok in ((work/'ed', True), (work/'q9-dell', False)):
                link.send(b'q9ssh\r')
                link.wait(b'SSH ready for one connection', 15)
                time.sleep(.5)
                cmd = q9ssh.command('127.0.0.1', work/'q9-dell')
                cmd[cmd.index('-i')+1] = str(key)
                cmd[cmd.index('Port=2222')] = 'Port='+str(port)
                client = subprocess.run(cmd+['echo', 'Q9ED'], capture_output=True, timeout=25)
                assert (client.returncode == 0 and client.stdout.strip() == b'Q9ED') == ok, \
                    (key.name, client.returncode, client.stdout[:120])
                link.wait(b'q9$ ', 15)
        finally:
            vm.kill()
    print('PASS Ed25519 login from /dd/SYS/sshkeys, sshuser.bin ignored while sshkeys exists')


def network_directory(out, work, disk, port):
    """The host key moves from /dd/SYS to /dd/ETC. The client still sees the pinned key."""
    import q9ssh
    with guest(out, disk, '+', port) as vm:
        try:
            exchange(vm)
            exchange(vm, 'netstat')
            exchange(vm, 'makdir /dd/ETC')
            exchange(vm, 'copy /dd/SYS/sshhost.der /dd/ETC/sshhost.der')
            exchange(vm, 'del /dd/SYS/sshhost.der')
            assert b'sshhost.der' not in exchange(vm, 'dir /dd/SYS')
            assert b'sshhost.der' in exchange(vm, 'dir /dd/ETC')
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            link.send(b'q9ssh\r')
            link.wait(b'SSH ready for one connection', 15)
            time.sleep(.5)
            cmd = q9ssh.command('127.0.0.1', work/'q9-dell')
            cmd[cmd.index('Port=2222')] = 'Port='+str(port)
            client = subprocess.run(cmd+['echo', 'Q9ETC'], capture_output=True, timeout=25)
            assert client.returncode == 0 and client.stdout.strip() == b'Q9ETC', client
            link.wait(b'q9$ ', 15)
        finally:
            vm.kill()
    print('PASS host key in /dd/ETC')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        disk = work/'disk.raw'
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 0))
            port = sock.getsockname()[1]
        seed(work, disk, Path(sys.argv[2]), Path(sys.argv[1]), port)
        for entropy in ('-', '+'):
            check(Path(sys.argv[1]), work, disk, entropy, port)
        print('PASS native entropy refusal, SSH shell, exec and SCP')
        peers(Path(sys.argv[1]), disk, port)
        long_output(Path(sys.argv[1]), work, disk, port)
        unusable_keys(Path(sys.argv[1]), work, disk, port)
        ed25519_login(Path(sys.argv[1]), work, disk, port)
        network_directory(Path(sys.argv[1]), work, disk, port)
