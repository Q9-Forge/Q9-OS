"""Check that SSH terminals ask for a login as soon as there are accounts.

Needs a desktop disk built with SSH: Q9_X64_DISK=1 Q9_X64_SSH=1 build.sh OUT"""
from pathlib import Path
import hashlib
import os
import re
import select
import socket
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disk_machine import start
from test_ssh import fixture_files
import q9ssh

SUPER, ADA = 'Sonne+Mond 27', 'blauer Tee'
ROUNDS = 100000
SHELL = rb'q9\$ $'


def account(name, password, owner):
    salt = os.urandom(16)
    value = hashlib.pbkdf2_hmac('sha256', password.encode(), salt, ROUNDS).hex()
    return f'{name},$q9p${ROUNDS}${salt.hex()}${value},{owner},128,/dd/CMDS,/dd,q9sh\r'


class Terminal:
    """Type lines on a stream and wait for a prompt."""
    def __init__(self, process):
        self.process = process

    def expect(self, pattern, timeout=30):
        data = bytearray()
        deadline = time.monotonic() + timeout
        while not re.search(pattern, data):
            ready = select.select([self.process.stdout], [], [], max(0, deadline - time.monotonic()))[0]
            if not ready:
                raise TimeoutError(f'{pattern!r}: {bytes(data)!r}')
            block = os.read(self.process.stdout.fileno(), 4096)
            assert block, ('closed', pattern, bytes(data))
            data.extend(block)
        return bytes(data)

    def send(self, line, pattern=SHELL):
        self.process.stdin.write(line.encode() + b'\r')
        self.process.stdin.flush()
        return self.expect(pattern)

    def closed(self, timeout=30):
        """Return the remaining output after the server ended the session."""
        self.process.stdin.flush()
        data = self.process.stdout.read()
        self.process.wait(timeout)
        return data


def passed(text):
    print('PASS', text, flush=True)


def run(out, with_accounts):
    with tempfile.TemporaryDirectory() as folder, socket.socket() as sock:
        work = Path(folder)
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
        sock.close()
        files = fixture_files(work)
        if with_accounts:
            files['SYS/password'] = (account('super', SUPER, '0.0') + account('ada', ADA, '1.1')).encode()

        def client(*command):
            cmd = q9ssh.command('127.0.0.1', work/'q9-dell')
            cmd[cmd.index('Port=2222')] = 'Port=' + str(port)
            return subprocess.Popen([*cmd, *command], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        with start(out, work, files, f'user,model=e1000,restrict=on,hostfwd=tcp:127.0.0.1:{port}-:2222') as vm:
            sessions = []
            try:
                console = Terminal(vm)
                if with_accounts:
                    console.expect(rb'press Enter to login')
                    console.send('', rb'User name: $')
                    console.send('super', rb'Password: $')
                    console.send(SUPER)
                else:
                    console.expect(SHELL)
                console.send('netstat')
                vm.stdin.write(b'q9ssh daemon &\r')
                vm.stdin.flush()
                console.expect(rb'SSH service ready')
                time.sleep(1)
                if not with_accounts:
                    sessions.append(client())
                    Terminal(sessions[-1]).expect(SHELL)
                    passed('without accounts SSH opens the shell')
                    return
                first, second = client(), client()
                sessions += [first, second]
                ada, boss = Terminal(first), Terminal(second)
                ada.expect(rb'User name: $')
                boss.expect(rb'User name: $')
                ada.send('ada', rb'Password: $')
                reply = ada.send(SUPER, rb'User name: $')
                assert b'password wrong' in reply and SUPER.encode() not in reply, reply
                ada.send('ada', rb'Password: $')
                reply = ada.send(ADA)
                assert ADA.encode() not in reply, reply
                text = ada.send('printenv').replace(b'\r', b'\n')
                assert re.search(rb'^USER=ada$', text, re.M), text
                assert b'only the superuser' in ada.send('passwd -d super')
                passed('an SSH terminal asks for name and password')

                boss.send('super', rb'Password: $')
                boss.send(SUPER)
                text = boss.send('ps aux').replace(b'\r', b'\n')
                assert re.search(rb'\n *ada ', text) and re.search(rb'\n *super ', text), text
                passed('two SSH terminals run with their own users')

                first.stdin.write(b'ex\r')
                ada.closed()
                third = client()
                sessions.append(third)
                guest = Terminal(third)
                guest.expect(rb'User name: $')
                for last in (False, False, True):
                    guest.send('ada', rb'Password: $')
                    if not last:
                        guest.send('falsch falsch', rb'User name: $')
                third.stdin.write(b'falsch falsch\r')
                assert SHELL not in guest.closed()
                passed('logout and three wrong passwords end the connection')

                fourth = client('echo', 'Q9EXEC')
                sessions.append(fourth)
                assert b'Q9EXEC' in Terminal(fourth).closed()
                passed('remote commands need the key only')

                # Lost connections: one while logged in, two at the password prompt.
                second.kill()
                for _ in range(2):
                    lost = client()
                    sessions.append(lost)
                    Terminal(lost).expect(rb'User name: $')
                    Terminal(lost).send('ada', rb'Password: $')
                    lost.kill()
                both = [client(), client()]
                sessions += both
                for process in both:
                    Terminal(process).expect(rb'User name: $')
                    process.kill()
                passed('terminals are free again after lost connections')

                rescue = client('del', '/dd/SYS/password')
                sessions.append(rescue)
                Terminal(rescue).closed()
                sessions.append(client())
                Terminal(sessions[-1]).expect(SHELL)
                passed('the key holder can remove a lost password')
            finally:
                for process in sessions:
                    process.kill()
                vm.kill()


if __name__ == '__main__':
    for accounts in ([True, False] if len(sys.argv) < 3 else [sys.argv[2] == 'accounts']):
        run(Path(sys.argv[1]).resolve(), accounts)
