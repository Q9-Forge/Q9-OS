#!/usr/bin/env python3
"""Use pinned OpenSSH for a Q9 shell, sequential updates or a remote reboot."""
import argparse
import getpass
import ipaddress
from pathlib import Path
import subprocess
import time
import select
import os
import sys
import termios
import tty


def command(address, identity, upload=None):
    host = 'q9@' + str(ipaddress.IPv4Address(address))
    options = ['-F', '/dev/null', '-i', str(identity),
               '-o', 'IdentitiesOnly=yes', '-o', 'IdentityAgent=none',
               '-o', 'BatchMode=yes', '-o', 'Port=2222',
               '-o', 'StrictHostKeyChecking=yes', '-o', 'HostKeyAlias=q9-zero',
               '-o', 'GlobalKnownHostsFile=/dev/null',
               '-o', 'UserKnownHostsFile=' + str(identity) + '.known_hosts',
               '-o', 'KexAlgorithms=ecdh-sha2-nistp256',
               '-o', 'HostKeyAlgorithms=ecdsa-sha2-nistp256',
               '-o', 'Ciphers=aes128-gcm@openssh.com', '-q']
    if upload is None:
        return ['ssh', '-T', *options, host]
    name = upload.name.removesuffix('.mod')
    if not name.isascii() or not name.isalnum() or name.lower()!=name:
        raise ValueError('Use the Q9 module name or q9boot as the filename')
    return ['scp', '-X', 'nrequests=1', '-X', 'buffer=4096', '-l', '72',
            *options, str(upload.resolve()), host + ':' + name]


def reboot(cmd):
    """Send the existing shell command once, only after an authenticated prompt."""
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL) as client:
        try:
            end = time.monotonic() + 45
            output = bytearray()
            while b'q9$ ' not in output:
                wait = end - time.monotonic()
                if wait <= 0 or not select.select([client.stdout], [], [], wait)[0]:
                    return 1
                data = os.read(client.stdout.fileno(), 512)
                if not data or len(output) > 4096:
                    return 1
                output.extend(data)
            client.stdin.write(b'reboot\r')
            client.stdin.flush()
            # A reset can drop the TCP connection without a FIN. Never
            # retry a destructive command after an ambiguous disconnect.
            try:
                client.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
            print('Reboot requested. Reconnect to confirm startup.')
            return 0
        finally:
            if client.poll() is None:
                client.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--identity', type=Path, default=Path.home()/'.ssh/q9-zero')
    parser.add_argument('--send', type=Path, action='append', default=[],
                        help='Send a module or q9boot. Repeat for a daemon.')
    parser.add_argument('--reboot', action='store_true',
                        help='Request a reboot after all uploads succeed')
    args = parser.parse_args()
    if not args.identity.is_file() or not Path(str(args.identity)+'.known_hosts').is_file():
        parser.error('Both an identity and its .known_hosts pin are required')
    if any(not path.is_file() for path in args.send):
        parser.error('Missing input file')
    if not sys.stdin.isatty():
        parser.error('Use a local terminal')
    try:
        address = ipaddress.IPv4Address(getpass.getpass('Zero IPv4 address (hidden): '))
    except ValueError:
        parser.error('Expected an IPv4 address')
    try:
        uploads = [command(address, args.identity, path) for path in args.send]
    except ValueError as error:
        parser.error(str(error))
    for upload in uploads:
        status = subprocess.call(upload)
        if status:
            return status
    cmd = command(address, args.identity)
    if args.reboot:
        return reboot(cmd)
    if uploads:
        return 0
    saved = termios.tcgetattr(sys.stdin)
    try:
        tty.setraw(sys.stdin)
        return subprocess.call(cmd)
    finally:
        termios.tcsetattr(sys.stdin, termios.TCSADRAIN, saved)


if __name__ == '__main__':
    sys.exit(main())
