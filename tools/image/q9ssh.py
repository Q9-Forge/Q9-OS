#!/usr/bin/env python3
"""Use pinned OpenSSH for a Q9 shell, sequential updates or a remote reboot."""
import argparse
import base64
import hashlib
import tempfile
import re
import getpass
import ipaddress
from pathlib import Path
import subprocess
import time
import select
import socket
import secrets
import os
import sys
import termios
import tty


def candidate(data, sender, nonce, local):
    version = b'02' if len(nonce) == 32 else b'01'
    if sender[1] != 2222 or data != b'Q9SSH!' + version + nonce:
        return None
    ip = ipaddress.IPv4Address(sender[0])
    net = local.network
    if ip not in net or ip in (local.ip, net.network_address, net.broadcast_address):
        return None
    return ip


def locate(sock, local, timeout, public=None):
    nonce = secrets.token_bytes(16)
    if public:
        nonce += hashlib.sha256(nonce + public).digest()[:16]
    request = (b'Q9SSH?02' if public else b'Q9SSH?01') + nonce
    until = time.monotonic() + timeout
    found = set()
    while time.monotonic() < until:
        sock.sendto(request, ('255.255.255.255', 2222))
        end = min(until, time.monotonic() + 1)
        while (wait := end - time.monotonic()) > 0:
            if not select.select([sock], [], [], wait)[0]:
                break
            data, sender = sock.recvfrom(len(request)+1)
            ip = candidate(data, sender, nonce, local)
            if ip is not None:
                found.add(ip)
        if len(found) > 1:
            raise ValueError('Multiple Q9 SSH servers replied. Use manual addressing.')
        if found:
            return found.pop()
    raise TimeoutError('No Q9 SSH reply')


def discover(interface, timeout=8, identity=None):
    # Constrain discovery to one explicitly selected Mac interface.
    from netcheck_peer import bind_interface
    index = socket.if_nametoindex(interface)
    if not index:
        raise ValueError('Unknown interface')
    config = subprocess.check_output(['/sbin/ifconfig', interface],
                                     stderr=subprocess.DEVNULL, text=True)
    for line in config.splitlines():
        fields = line.split()
        if len(fields) >= 6 and fields[0] == 'inet' and fields[2] == 'netmask' and fields[4] == 'broadcast':
            mask = ipaddress.IPv4Address(int(fields[3], 16))
            local = ipaddress.IPv4Interface(f'{fields[1]}/{mask}')
            break
    else:
        raise ValueError('No IPv4 broadcast interface')
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        bind_interface(sock, interface)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.bind((str(local.ip), 0))
        public = None
        if identity and Path(identity).name in ('q9-pi400','q9-dell'):
            fields = Path(str(identity)+'.pub').read_bytes().split()
            if len(fields) < 2:
                raise ValueError('Missing public identity')
            public = base64.b64decode(fields[1], validate=True)
        return locate(sock, local, timeout, public)


def command(address, identity, upload=None, remote=None, download=False):
    host = 'q9@' + str(ipaddress.IPv4Address(address))
    known_hosts = str(identity) + '.known_hosts'
    if any(c in known_hosts for c in '\r\n"'):
        raise ValueError('Invalid character in the SSH host pin path')
    options = ['-F', '/dev/null', '-i', str(identity),
               '-o', 'IdentitiesOnly=yes', '-o', 'IdentityAgent=none',
               '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=10', '-o', 'Port=2222',
               '-o', 'StrictHostKeyChecking=yes', '-o', 'HostKeyAlias=' + (Path(identity).name if Path(identity).name in ('q9-pi400','q9-dell') else 'q9-zero'),
               '-o', 'GlobalKnownHostsFile=/dev/null',
               '-o', 'UserKnownHostsFile="' + known_hosts + '"',
               '-o', 'KexAlgorithms=ecdh-sha2-nistp256',
               '-o', 'HostKeyAlgorithms=ecdsa-sha2-nistp256',
               '-o', 'Ciphers=aes128-gcm@openssh.com', '-q']
    if upload is None:
        return ['ssh', '-T', *options, host]
    if remote is None:
        name = upload.name.removesuffix('.mod')
        if not name.isascii() or not name.isalnum() or name.lower()!=name:
            raise ValueError('Use the Q9 module name or q9boot as the filename')
    else:
        name = remote
        if (len(name) >= 128 or not name.startswith(('/dd/scripts/', '/dd/games/', '/dd/files/', '/dd/cmds/'))
                or any(not re.fullmatch(r'[a-zA-Z0-9_-][a-zA-Z0-9._-]{0,62}', part)
                       or part.endswith('.') for part in name.split('/')[3:])):
            raise ValueError('Expected a complete Q9 file path in scripts, games, files or cmds')
    pair = [str(upload.resolve()), host + ':' + name]
    # The receiver advertises its own burst budget. Keep a single SFTP
    # request outstanding so a slow SD write cannot queue multiple blocks.
    return ['scp', '-X', 'nrequests=1', '-X', 'buffer=16384',
            *options, *(pair[::-1] if download else pair)]


def copy_file(address, identity, put, get):
    if put:
        local, remote = put
        if not Path(local).is_file():
            raise ValueError('Missing input file')
        return subprocess.call(command(address, identity, Path(local), remote))
    remote, local = get
    target = Path(local)
    if os.path.lexists(target):
        raise ValueError('Local destination exists')
    # Publish only after scp succeeds. link never replaces a racing writer.
    with tempfile.TemporaryDirectory(dir=target.parent) as folder:
        stage = Path(folder)/'part'
        rc = subprocess.call(command(address, identity, stage, remote, True))
        if not rc:
            stage.chmod(0o600)
            os.link(stage, target)
        return rc


def authenticated_prompt(cmd, restart=False):
    """Check the pinned shell and optionally issue one reboot."""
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
            if not restart:
                client.stdin.write(b'exit\r')
                client.stdin.flush()
                client.wait(timeout=10)
                print('Authenticated Q9 shell verified')
                return 0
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
        except (OSError, subprocess.TimeoutExpired):
            return 1
        finally:
            if client.poll() is None:
                client.kill()


def inventory(cmd, remote):
    # Only inventory is safe to retry after an ambiguous disconnect.
    for attempt in range(3):
        result = subprocess.run([*cmd, 'q9sum ' + remote], stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=120)
        if result.returncode != 255 or attempt == 2:
            break
        time.sleep(1)
    match = re.fullmatch(rb'([0-9a-f]{64}|-{64}) ([-LBS])\n', result.stdout)
    if result.returncode or not match:
        raise ValueError('Cannot verify remote inventory for ' + remote)
    return match[1].decode(), match[2].decode()


def synchronize(address, identity, pairs, restart=False, interface=None, dry_run=False):
    cmd = command(address, identity)
    plan = []
    pending = []
    seen = set()
    for local, remote in pairs:
        path = Path(local)
        if not path.is_file() or remote.lower() in seen:
            raise ValueError('Missing source or duplicate destination')
        seen.add(remote.lower())
        if remote.startswith('/'):
            transfer = command(address, identity, path, remote)
        else:
            transfer = command(address, identity, path)
            if remote != path.name.removesuffix('.mod'):
                raise ValueError('Installer name must match the local filename')
        sha = hashlib.sha256()
        with path.open('rb') as src:
            for block in iter(lambda: src.read(65536), b''):
                sha.update(block)
        desired = sha.hexdigest()
        old, loaded = inventory(cmd, remote)
        if old == desired:
            if loaded == 'S':
                pending.append((remote, desired))
                print('Staged, reboot pending', remote)
            else:
                print('Unchanged', remote)
            continue
        if remote.startswith('/'):
            host = transfer[-1].split(':', 1)[0]
            transfer[-1] = host + ':/sync/' + old + desired + remote
        plan.append((remote, transfer, desired, loaded != '-'))
    reboot_needed = bool(pending)
    for remote, transfer, desired, loaded in plan:
        if dry_run:
            print('Would update', remote, '(restart)' if loaded else '(live)')
            continue
        if subprocess.call(transfer, stdin=subprocess.DEVNULL):
            raise ValueError('Transfer failed for ' + remote)
        actual, active = inventory(cmd, remote)
        if actual != desired:
            raise ValueError('Readback failed for ' + remote)
        reboot_needed |= loaded or active != '-'
        print('Verified', remote)
    if dry_run or not reboot_needed:
        return 0
    if not restart:
        print('Reboot required for resident changes')
        return 0
    if authenticated_prompt(cmd, True):
        return 1
    time.sleep(7)
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        try:
            if interface:
                address = discover(interface, timeout=4, identity=identity)
            cmd = command(address, identity)
            if not authenticated_prompt(cmd):
                for remote, desired in pending + [(r, d) for r, _, d, _ in plan]:
                    actual, active = inventory(cmd, remote)
                    if actual != desired or active == 'S':
                        raise ValueError('Post-boot verification failed for ' + remote)
                return 0
        except OSError:
            pass
        time.sleep(2)
    raise ValueError('Restart could not be confirmed')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--identity', type=Path, default=Path.home()/'.ssh/q9-zero')
    targets = parser.add_mutually_exclusive_group()
    targets.add_argument('--discover', metavar='INTERFACE',
                         help='Find a waiting Q9 SSH daemon on this Mac LAN interface')
    targets.add_argument('--address', type=ipaddress.IPv4Address,
                         help='Connect to this Q9 IPv4 address without prompting')
    parser.add_argument('--send', type=Path, action='append', default=[],
                        help='Send a module or q9boot. Repeat for a daemon.')
    parser.add_argument('--sync', nargs=2, action='append', metavar=('LOCAL', 'REMOTE'),
                        help='Sync a changed file or installer target. Repeat for a batch.')
    parser.add_argument('--dry-run', action='store_true', help='Preview --sync changes')
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument('--exec', dest='execute', nargs=argparse.REMAINDER,
                         help='Run one non-interactive Q9 command with arguments')
    actions.add_argument('--put', nargs=2, metavar=('LOCAL', 'REMOTE'),
                         help='Copy to a new file on Q9')
    actions.add_argument('--get', nargs=2, metavar=('REMOTE', 'LOCAL'),
                         help='Copy from Q9 to a new local file')
    actions.add_argument('--check', action='store_true',
                         help='Verify the pinned SSH shell and exit')
    actions.add_argument('--reboot', action='store_true',
                        help='Request a reboot after all uploads succeed')
    args = parser.parse_args()
    if args.execute is not None and (not args.execute or args.sync or args.send):
        parser.error('Use --exec with one program and its arguments')
    if args.sync and (args.put or args.get or args.send or args.check):
        parser.error('Use --sync separately from other transfers')
    if args.dry_run and not args.sync:
        parser.error('Use --dry-run with --sync')
    if args.send and (args.put or args.get):
        parser.error('Use a separate invocation for module installs')
    if not args.identity.is_file() or not Path(str(args.identity)+'.known_hosts').is_file():
        parser.error('Both an identity and its .known_hosts pin are required')
    if any(not path.is_file() for path in args.send):
        parser.error('Missing input file')
    unattended = args.send or args.reboot or args.check or args.put or args.get or args.execute or args.sync
    if not sys.stdin.isatty() and not ((args.discover or args.address) and unattended):
        parser.error('Use a local terminal')
    try:
        if args.discover:
            address = discover(args.discover, identity=args.identity)
        elif args.address:
            address = args.address
        else:
            address = ipaddress.IPv4Address(getpass.getpass('Q9 IPv4 address (hidden): '))
    except (ValueError, OSError, subprocess.CalledProcessError):
        parser.error('Expected a single local Q9 SSH reply' if args.discover else 'Expected an IPv4 address')
    if args.execute:
        return subprocess.call([*command(address, args.identity), ' '.join(args.execute)],
                               stdin=subprocess.DEVNULL)
    if args.sync:
        try:
            return synchronize(address, args.identity, args.sync, args.reboot, args.discover, args.dry_run)
        except subprocess.TimeoutExpired:
            parser.error('Remote inventory timed out')
        except (ValueError, OSError) as error:
            parser.error(str(error))
    if args.put or args.get:
        try:
            return copy_file(address, args.identity, args.put, args.get)
        except (ValueError, OSError) as error:
            parser.error(str(error))
    try:
        uploads = [command(address, args.identity, path) for path in args.send]
    except ValueError as error:
        parser.error(str(error))
    for upload in uploads:
        status = subprocess.call(upload)
        if status:
            return status
    cmd = command(address, args.identity)
    if args.reboot or args.check:
        return authenticated_prompt(cmd, args.reboot)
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
