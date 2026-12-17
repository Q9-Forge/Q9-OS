"""Serve a read-only Q9 image or module with optional serial RAM bootstrap."""
import argparse
import contextlib
import getpass
import hashlib
import ipaddress
from pathlib import Path
import select
import socket
import struct
import subprocess
import sys
import time
import os
import warnings
import zlib

import update_tool

CHECK = b'Q9CHECK1'
READY = b'Q9READY1'
PORT = 9000


def frame(tag, address):
    data = struct.pack('<4sI', tag, int(address))
    return data + struct.pack('<I', zlib.crc32(data))


def pair(link, host, timeout=60, module=None, *, terminal_key=None):
    """Exchange test addresses only on the dedicated Zero bench cable."""
    link.expect(b'Q9 Pi Zero USB serial update window', timeout)
    if terminal_key is not None:
        if module is not None or len(terminal_key)!=32:
            raise ValueError('Invalid terminal pairing')
        link.write(b'term\r')
        link.expect(b'Q9NET TERM 1')
        data = struct.pack('<4sI', b'TRM1', int(host)) + terminal_key
        link.write(data + struct.pack('<I', zlib.crc32(data)))
    elif module is None:
        link.write(b'peer\r')
        link.expect(b'Q9NET PEER 2')
        link.write(frame(b'PEER', host))
    else:
        link.write(b'module\r')
        link.expect(b'Q9NET MODULE 1')
        data = struct.pack('<4sI', b'MOD1', int(host)) + hashlib.sha256(module).digest()
        link.write(data + struct.pack('<I', zlib.crc32(data)))
    link.expect(b'Q9NET FRAME OK')
    print('Test peer frame accepted')
    deadline = time.monotonic() + timeout
    while len(link.buffer) < 12:
        wait = deadline - time.monotonic()
        if wait <= 0 or not select.select([link.fd], [], [], wait)[0]:
            raise TimeoutError('No station acknowledgment')
        chunk = os.read(link.fd, 12-len(link.buffer))
        if not chunk:
            raise EOFError('Disconnected during pairing')
        link.buffer.extend(chunk)
    data = bytes(link.buffer[:12])
    del link.buffer[:12]
    if data.startswith(b'Q9NET DIFF'):
        raise ValueError('Test peer is outside the station subnet')
    address = ipaddress.IPv4Address(struct.unpack_from('<I', data, 4)[0])
    if data != frame(b'ZERO', address) or address == host or address.is_unspecified:
        raise ValueError('Invalid test peer acknowledgment')
    return address


def load_module(path, name):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from q9build.module_format import ARM32_MODULE_SYNC, FORMAT_REVISION, HEADER_SIZE, CRC_RESIDUE, crc24
    if not HEADER_SIZE + 4 <= path.stat().st_size <= 65536:
        raise ValueError('Invalid module size')
    data = path.read_bytes()
    sync, rev, size, offset, kind = struct.unpack_from('<HHI4xI2xH', data)
    expected = {'netip': 0x0c01, 'wifipi': 0x0e01}[name]
    if (sync != ARM32_MODULE_SYNC or rev != FORMAT_REVISION or kind != expected
            or size != len(data) or size % 4 or not HEADER_SIZE <= offset < size-4
            or not data.startswith(name.encode('ascii')+b'\0',offset)
            or crc24(data) != CRC_RESIDUE):
        raise ValueError('Invalid Zero module')
    return data


def load(path):
    packet = path.read_bytes()
    update_tool.validate(packet)
    if update_tool.HEADER.unpack_from(packet)[2] != 0:
        raise ValueError('Expected a Pi Zero package')
    return packet


def respond(packet, request):
    if request == CHECK:
        return READY
    if len(request) != 6:
        return None
    offset, count = struct.unpack('!IH', request)
    if not 1 <= count <= 448 or offset + count > len(packet):
        return None
    return request[:4] + packet[offset:offset+count]


def serve(packet, udp, tcp, allowed, deadline):
    while time.monotonic() < deadline:
        ready, _, _ = select.select([udp, tcp], [], [], .25)
        if udp in ready:
            request, sender = udp.recvfrom(9)
            if sender[0] == allowed:
                response = respond(packet, request)
                if response:
                    udp.sendto(response, sender)
        if tcp in ready:
            conn, sender = tcp.accept()
            with conn:
                if sender[0] != allowed:
                    continue
                conn.settimeout(2)
                try:
                    msg = bytearray()
                    while len(msg) < len(CHECK):
                        block = conn.recv(len(CHECK)-len(msg))
                        if not block:
                            break
                        msg.extend(block)
                    if msg == CHECK:
                        conn.sendall(READY)
                        conn.shutdown(socket.SHUT_WR)
                except OSError:
                    pass


def bind_interface(sock, interface):
    # Darwin IP_BOUND_IF. Keep both reply paths on the selected NIC even
    # when Ethernet and Wi-Fi have addresses on the same subnet.
    if sys.platform != 'darwin':
        raise ValueError('Interface selection requires macOS')
    index = socket.if_nametoindex(interface)
    option = getattr(socket, 'IP_BOUND_IF', 25)
    sock.setsockopt(socket.IPPROTO_IP, option, index)
    if sock.getsockopt(socket.IPPROTO_IP, option) != index:
        raise OSError('Interface binding failed')


def local_address(value):
    address = ipaddress.IPv4Address(value)
    if (not address.is_private or address.is_unspecified or address.is_multicast
            or address.is_reserved or address.is_loopback):
        raise ValueError('Expected local unicast endpoint')
    return address


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path)
    parser.add_argument('--interface', help='Mac interface for both UDP and TCP')
    parser.add_argument('--port', help='Confirmed Zero serial device for pairing at boot')
    parser.add_argument('--module', choices=('netip','wifipi'), help='Serve an individual Q9 module')
    parser.add_argument('--ram', type=Path, help='Bootstrap the installer from a Zero RAM image')
    args = parser.parse_args()
    if (args.module or args.ram) and not args.port:
        parser.error('Module or RAM transfer requires a confirmed serial port')
    packet = load_module(args.packet,args.module) if args.module else load(args.packet)
    ram = load(args.ram) if args.ram else None
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp, socket.socket() as tcp, \
            warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        if args.interface:
            for sock in (udp, tcp):
                bind_interface(sock, args.interface)
            host = local_address(subprocess.check_output(
                ['/usr/sbin/ipconfig', 'getifaddr', args.interface],
                stderr=subprocess.DEVNULL, text=True).strip())
        else:
            host = local_address(getpass.getpass('Local interface IPv4 (hidden): '))
        udp.bind((str(host), PORT))
        tcp.bind((str(host), PORT))
        if args.port:
            with contextlib.closing(update_tool.Serial(args.port)) as link:
                print('Waiting for Zero boot window', flush=True)
                if ram:
                    link.expect(b'Q9 Pi Zero USB serial update window', 600)
                    link.write(b'update\r')
                    update_tool.transfer(link,ram)
                    print('RAM image verified and boot acknowledged',flush=True)
                client = local_address(pair(link, host, 120, packet if args.module else None))
        else:
            client = local_address(getpass.getpass('Allowed Zero IPv4 (hidden): '))
        tcp.listen(1)
        print('Read-only test peer active for five minutes.', flush=True)
        serve(packet, udp, tcp, str(client), time.monotonic()+300)


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, EOFError, Warning, KeyboardInterrupt, subprocess.CalledProcessError):
        raise SystemExit('Peer stopped. Check package and local interface.') from None
