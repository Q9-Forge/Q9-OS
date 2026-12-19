"""Test tcpecho on the Zero paired via the specified serial link. No IP logging."""
import argparse
import contextlib
from pathlib import Path
import secrets
import socket
import subprocess
import time

import netcheck_peer as peer
import update_tool


def receive(sock, count):
    result = bytearray()
    while len(result) < count:
        chunk = sock.recv(count - len(result))
        if not chunk:
            raise EOFError()
        result.extend(chunk)
    return result


def verify(connect):
    # Keep both connections open. Verify a partial response before sending
    # FIN so a single-client implementation cannot pass by serializing them.
    with contextlib.ExitStack() as stack:
        sockets = [stack.enter_context(connect()) for _ in range(2)]
        payloads = [secrets.token_bytes(n) for n in (4099, 8193)]
        for sock, data in zip(sockets, payloads):
            sock.settimeout(30)
            sock.sendall(data[:317])
        for sock, data in zip(reversed(sockets), reversed(payloads)):
            if receive(sock, 317) != data[:317]:
                raise ValueError('prefix')
        for sock, data in zip(sockets, payloads):
            sock.sendall(data[317:])
            sock.shutdown(socket.SHUT_WR)
        for sock, data in zip(sockets, payloads):
            if receive(sock, len(data)-317) != data[317:] or sock.recv(1):
                raise ValueError('payload')
    print('PASS two concurrent TCP connections, 4099 and 8193 bytes, exact echo and EOF')


def bootstrap(args,port,terminal_key=None):
    packet = peer.load(args.ram)
    host = peer.local_address(subprocess.check_output(
        ['/usr/sbin/ipconfig', 'getifaddr', args.interface],
        stderr=subprocess.DEVNULL, text=True).strip())
    with contextlib.closing(update_tool.Serial(args.port)) as link:
        print('Waiting for Zero reboot',flush=True)
        link.expect(b'Q9 Pi Zero USB serial update window',600)
        link.write(b'update\r')
        print('Sending RAM image',flush=True)
        update_tool.transfer(link,packet)
        print('RAM checksum and boot acknowledged',flush=True)
        target = peer.local_address(peer.pair(link,host,120,terminal_key=terminal_key))
    print('Paired. Run '+('q9term' if terminal_key else 'tcpecho')+' at the Zero shell.',flush=True)
    deadline = time.monotonic()+600

    def connect():
        while time.monotonic()<deadline:
            sock = socket.socket()
            try:
                peer.bind_interface(sock,args.interface)
                sock.bind((str(host),0))
                sock.settimeout(3)
                sock.connect((str(target),port))
                return sock
            except (TimeoutError, ConnectionRefusedError):
                sock.close()
                time.sleep(.5)
            except OSError:
                sock.close()
                raise
        raise TimeoutError()
    return connect


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True, help='confirmed Pi Zero serial port')
    parser.add_argument('--interface', required=True, help='Mac network interface')
    parser.add_argument('--ram', type=Path, required=True, help='Zero RAM packet with socket demo')
    args = parser.parse_args()
    connect = bootstrap(args,19009)
    verify(connect)


if __name__=='__main__':
    try:
        main()
    except (ValueError, OSError, EOFError, subprocess.CalledProcessError) as error:
        raise SystemExit('Echo check failed: '+type(error).__name__) from None
