"""Check accounts, login, su and passwd on the FAT32 desktop disk, also across a restart."""
from pathlib import Path
import hashlib
import os
import re
import select
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disk_machine import start

SHELL = rb'q9\$ $'
SUPER, ADA, ADA_NEW = 'Sonne+Mond 27', 'grüner Tee', 'blauer Tee'

out = Path(sys.argv[1]).resolve()
show = '-v' in sys.argv


class Console:
    """Type lines on the serial console and wait for the next prompt."""
    def __init__(self, vm):
        self.vm = vm

    def expect(self, pattern, timeout=25):
        data = bytearray()
        deadline = time.monotonic() + timeout
        while not re.search(pattern, data):
            if not select.select([self.vm.stdout], [], [], max(0, deadline - time.monotonic()))[0]:
                raise TimeoutError(f'{pattern!r}: {bytes(data)!r}')
            block = os.read(self.vm.stdout.fileno(), 4096)
            assert block, bytes(data)
            data.extend(block)
        text = bytes(data)
        if show:
            print(text.decode('utf-8', 'replace').replace('\r', '\n'))
        return text

    def send(self, line, pattern=SHELL):
        self.vm.stdin.write(line.encode() + b'\r')
        self.vm.stdin.flush()
        return self.expect(pattern)

    def secret(self, line, pattern=SHELL):
        reply = self.send(line, pattern)
        assert line.encode() not in reply, 'the password was echoed'
        return reply


def passed(text):
    print('PASS', text, flush=True)


def password_file(console):
    lines = re.findall(rb'^[a-z]+,.*$', console.send('list /dd/SYS/password').replace(b'\r', b'\n'), re.M)
    return {line.split(b',')[0].decode(): line.decode().split(',') for line in lines}


def matches(field, password):
    _, mark, rounds, salt, value = field.split('$')
    assert mark == 'q9p'
    return hashlib.pbkdf2_hmac('sha256', password.encode(), bytes.fromhex(salt), int(rounds)).hex() == value


def new_password(c, command, password, pattern=SHELL):
    c.send(command, rb'New password: $')
    c.secret(password, rb'Repeat password: $')
    return c.secret(password, pattern)


with tempfile.TemporaryDirectory() as folder:
    with start(out, Path(folder), {}, 'none') as vm:
        try:
            c = Console(vm)
            c.expect(SHELL)
            assert b'no accounts yet' in c.send('passwd -a ada')
            c.send('login')
            c.send('echo nested')
            c.send('ex')
            assert b'press Enter' not in c.send('tsmon -1')
            c.send('logout')
            passed('a system without accounts starts the shell')

            c.send('passwd super', rb'New password: $')
            assert b'at least 8' in c.secret('kurz')
            c.send('passwd super', rb'New password: $')
            c.secret(SUPER, rb'Repeat password: $')
            assert b'differ' in c.secret(SUPER+'x')
            assert b'(0.0) created' in new_password(c, 'passwd super', SUPER)
            assert b'(1.1) created' in new_password(c, 'passwd -a ada', ADA)
            assert b'(1.2) created' in new_password(c, 'passwd -a bob', 'bobs Kennwort')
            assert b'exists' in c.send('passwd -a ada')
            assert b'in use' in c.send('passwd -a eva 1.2')
            accounts = password_file(c)
            assert list(accounts) == ['super', 'ada', 'bob'], accounts
            assert matches(accounts['super'][1], SUPER) and matches(accounts['ada'][1], ADA)
            assert len({a[1].split('$')[3] for a in accounts.values()}) == 3
            assert b'.new' not in c.send('dir /dd/SYS') and b'.old' not in c.send('dir /dd/SYS')
            passed('accounts hold salted hashes')

            c.send('tsmon -1', rb'press Enter to login')
            c.send('', rb'User name: $')
            c.send('super', rb'Password: $')
            c.secret(SUPER)
            c.send('logout')
            passed('tsmon asks for a login, without accounts it does not')

            c.send('login ada', rb'Password: $')
            assert b'password wrong' in c.secret(SUPER, rb'User name: $')
            c.send('nobody', rb'Password: $')
            c.secret(ADA, rb'User name: $')
            c.send('ada', rb'Password: $')
            c.secret(ADA)
            assert re.search(rb'^USER=ada\r?$', c.send('printenv').replace(b'\r', b'\n'), re.M)
            assert re.search(rb'\n *ada ', c.send('ps aux').replace(b'\r', b'\n'))
            passed('login sets user ID and environment')

            assert b'only the superuser' in c.send('passwd -a eva')
            assert b'only the superuser' in c.send('passwd bob')
            c.send('passwd', rb'Current password: $')
            assert b'wrong password' in c.secret('falsch falsch')
            c.send('passwd', rb'Current password: $')
            c.secret(ADA, rb'New password: $')
            c.secret(ADA_NEW, rb'Repeat password: $')
            assert b'Password changed' in c.secret(ADA_NEW)
            passed('a user changes the own password only')

            c.send('su', rb'Password: $')
            assert b'password wrong' in c.secret(ADA_NEW)
            c.send('su super', rb'Password: $')
            c.secret(SUPER)
            assert b'last superuser' in c.send('passwd -d super')
            c.send('passwd -d bob')
            accounts = password_file(c)
            assert list(accounts) == ['super', 'ada'] and matches(accounts['ada'][1], ADA_NEW)
            c.send('ex')
            c.send('ex')
            passed('su needs the password, the superuser removes accounts')
        finally:
            vm.kill()
    saved = ''.join(','.join(a)+'\r' for a in accounts.values()).encode()
    second = Path(folder)/'second'
    second.mkdir()
    with start(out, second, {'SYS/password': saved}, 'none') as vm:
        try:
            c = Console(vm)
            c.expect(rb'press Enter to login')
            c.send('', rb'User name: $')
            c.send('ada', rb'Password: $')
            c.secret(ADA_NEW)
            c.send('ex', rb'press Enter to login')
            c.send('', rb'User name: $')
            c.send('super', rb'Password: $')
            c.secret(SUPER)
            passed('the console asks for a login after a restart')
        finally:
            vm.kill()
