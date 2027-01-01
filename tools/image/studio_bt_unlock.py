"""Unlock one Q9 Bluetooth vault through its pinned SSH exec channel."""

import argparse
import filecmp
import os
from pathlib import Path
import plistlib
import select
import shutil
import subprocess
import sys
import time

from q9ssh import command

WAITING = b'Q9BT1 waiting\n'
QUEUED = b'Q9BT1 queued\n'
LOADED = b'Q9BT1 loaded\n'
SEND = b'Q9BT1 send\n'


def read_line(stream, timeout=10):
    deadline = time.monotonic() + timeout
    line = bytearray()
    while len(line) < 64:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([stream], [], [], remaining)[0]:
            raise TimeoutError('Timed out waiting for the Bluetooth unlock protocol')
        byte = os.read(stream.fileno(), 1)
        if not byte:
            raise ValueError('Q9 did not offer the Bluetooth unlock protocol')
        line.extend(byte)
        if byte == b'\n':
            return bytes(line)
    raise ValueError('Invalid Bluetooth unlock reply')


def pinned_account(identity):
    pins = Path(str(identity) + '.known_hosts')
    result = subprocess.run(['/usr/bin/ssh-keygen', '-lf', pins, '-E', 'sha256'],
                            capture_output=True, check=True, text=True, timeout=10)
    lines = [line.split() for line in result.stdout.splitlines() if line]
    if len(lines) != 1 or len(lines[0]) < 2 or not lines[0][1].startswith('SHA256:'):
        raise ValueError('The Bluetooth broker needs exactly one pinned Q9 host key')
    return lines[0][1]


def get_state(ssh):
    probe = subprocess.run([*ssh, 'btunlock', 'status'], stdin=subprocess.DEVNULL,
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=12)
    if probe.returncode or probe.stdout not in (WAITING, QUEUED, LOADED):
        raise ValueError('The pinned Q9 host is not serving Bluetooth unlock')
    return probe.stdout


def send_key(ssh, helper, account):
    with subprocess.Popen([*ssh, 'btunlock', 'deliver'], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL) as client:
        key = bytearray(32)
        try:
            state = read_line(client.stdout)
            if state in (QUEUED, LOADED):
                return state
            if state != SEND:
                raise ValueError('Unexpected Bluetooth unlock challenge')
            with subprocess.Popen([helper, 'read', account], stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL) as keychain:
                try:
                    count = 0
                    while count < len(key):
                        if not select.select([keychain.stdout], [], [], 5)[0]:
                            raise TimeoutError('Keychain did not supply the vault key')
                        read = keychain.stdout.readinto1(memoryview(key)[count:])
                        if not read:
                            break
                        count += read
                    if keychain.wait(timeout=5) or count != len(key) or keychain.stdout.read(1):
                        raise ValueError('Keychain did not supply a 32-byte vault key')
                finally:
                    if keychain.poll() is None:
                        keychain.kill()
            client.stdin.write(key)
            client.stdin.close()
            if read_line(client.stdout) != QUEUED or client.wait(timeout=10):
                raise ValueError('Q9 rejected the Bluetooth vault key')
            return QUEUED
        finally:
            key[:] = bytes(len(key))
            if client.poll() is None:
                client.kill()


def install_agent(args, account):
    suffix = account.removeprefix('SHA256:')[:16].replace('/', '_').replace('+', '-')
    label = 'org.q9os.bluetooth-unlock.' + suffix
    path = Path.home() / 'Library' / 'LaunchAgents' / (label + '.plist')
    bundle = Path.home() / 'Library' / 'Application Support' / 'Q9 Bluetooth Broker' / suffix
    bundle.mkdir(mode=0o700, parents=True, exist_ok=True)
    if bundle.is_symlink() or bundle.stat().st_uid != os.getuid() or bundle.stat().st_mode & 0o077:
        raise ValueError('The Bluetooth broker needs a private local directory')

    # Login agents cannot assume access to the terminal user's project volume.
    # Keep a permission-restricted copy of this host's existing SSH identity.
    broker = Path(__file__).resolve()
    identity = Path('ssh') / args.identity.name
    (bundle / identity.parent).mkdir(mode=0o700, exist_ok=True)
    sources = [(broker, 'studio_bt_unlock.py', 0o600),
               (broker.with_name('q9ssh.py'), 'q9ssh.py', 0o600),
               (args.identity, identity, 0o600),
               (Path(str(args.identity) + '.known_hosts'), str(identity) + '.known_hosts', 0o600),
               (args.keychain_helper, 'btkeychain', 0o700)]
    for source, name, mode in sources:
        destination = bundle / name
        try:
            fd = os.open(destination, os.O_WRONLY | os.O_CREAT | os.O_EXCL, mode)
        except FileExistsError:
            if (destination.is_symlink() or destination.stat().st_uid != os.getuid() or
                destination.stat().st_mode & 0o077 or not filecmp.cmp(source, destination, shallow=False)):
                raise ValueError('A different Bluetooth broker file already exists')
        else:
            with os.fdopen(fd, 'wb') as stream, source.open('rb') as data:
                shutil.copyfileobj(data, stream)

    config = {
        'Label': label,
        'ProgramArguments': [sys.executable, str(bundle / 'studio_bt_unlock.py'),
                             '--address', args.address, '--identity', str(bundle / identity),
                             '--keychain-helper', str(bundle / 'btkeychain'), '--quiet'],
        'RunAtLoad': True,
        'StartInterval': 15,
        'StandardOutPath': '/dev/null',
        'StandardErrorPath': '/dev/null',
    }
    data = plistlib.dumps(config)
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        if path.is_symlink() or path.read_bytes() != data:
            raise ValueError('A different LaunchAgent already uses this Q9 host label')
    else:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(data)
    domain = f'gui/{os.getuid()}'
    check = subprocess.run(['/bin/launchctl', 'print', f'{domain}/{label}'],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=10)
    if check.returncode:
        subprocess.run(['/bin/launchctl', 'bootstrap', domain, path], check=True, timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--address', required=True)
    parser.add_argument('--identity', type=Path, required=True)
    parser.add_argument('--keychain-helper', type=Path, required=True)
    parser.add_argument('--enroll', action='store_true', help='Create the host key entry if it is missing')
    parser.add_argument('--install-agent', action='store_true', help='Unlock after each Q9 boot while logged in')
    parser.add_argument('--quiet', action='store_true')
    args = parser.parse_args()
    try:
        ssh = command(args.address, args.identity)
        account = pinned_account(args.identity)
        state = get_state(ssh)
        if state == WAITING:
            if args.enroll:
                subprocess.run([args.keychain_helper, 'enroll', account],
                               stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                               check=True, timeout=10)
            state = send_key(ssh, args.keychain_helper, account)
        if args.install_agent:
            install_agent(args, account)
        if not args.quiet:
            print(state.decode().strip())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f'Bluetooth unlock: {error}\n')


if __name__ == '__main__':
    main()
