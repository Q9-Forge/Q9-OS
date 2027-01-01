"""Run the TCP and UDP programs against small servers on the build host."""
from pathlib import Path
import socket
import sys
import tempfile
import threading

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disk_machine import start
from test_usb import exchange

HOST = '10.0.2.2'               # the build host as QEMU's user network shows it
DATA = bytes(range(256))*40+b'tail'   # several blocks, the last one short
FULL = bytes(448*3)             # ends on a block boundary
IAC = 255


def tcp(handler):
    """Serve every connection of a new port in the background."""
    server = socket.create_server(('127.0.0.1', 0))

    def serve():
        while True:
            peer, _ = server.accept()
            with peer:
                handler(peer)
    threading.Thread(target=serve, daemon=True).start()
    return server.getsockname()[1]


def http(peer):
    while b'\r\n\r\n' not in peer.recv(4096):
        pass
    peer.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: %d\r\n\r\n' % len(DATA)+DATA)


def telnet(peer):
    """Offer echo, request the window size, then answer one line."""
    peer.sendall(bytes([IAC, 251, 1, IAC, 253, 31])+b'name? ')
    replies = b''
    while not replies.endswith(b'\r\n'):
        data = peer.recv(100)
        if not data:
            return
        replies += data
    telnet.replies = replies
    peer.sendall(b'hello \xff\xff\r\nsecond line\r\n')


def collect(peer):
    collect.data = b''
    try:
        while data := peer.recv(4096):
            collect.data += data
    except ConnectionError as error:
        print('INFO connection ended with', error, 'after', len(collect.data), 'bytes')
    collect.done.set()


collect.done = threading.Event()


class Tftp(threading.Thread):
    """Block size option only. Drops the first copy of some packets."""
    files = {'data': DATA, 'full': FULL}

    def __init__(self):
        super().__init__(daemon=True)
        self.request = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.request.bind(('127.0.0.1', 0))

    def run(self):
        while True:
            packet, peer = self.request.recvfrom(1000)
            words = packet[2:].split(b'\0')
            assert words[1:4] == [b'octet', b'blksize', b'448'], packet
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
                s.bind(('127.0.0.1', 0))
                s.settimeout(20)
                self.serve(s, peer, packet[1], words[0].decode())

    def serve(self, s, peer, operation, name):
        options = b'\0\x06blksize\x00448\0'
        if operation == 1:
            if name not in self.files:
                s.sendto(b'\0\x05\0\x01no such file\0', peer)
                return
            data = self.files[name]
            packets = [options]+[b'\0\x03'+n.to_bytes(2, 'big')+data[at:at+448]
                                 for n, at in enumerate(range(0, len(data)+1, 448), 1)]
            for number, packet in enumerate(packets):
                while True:
                    if number != 3 or name in self.dropped:
                        s.sendto(packet, peer)
                    self.dropped.add(name)
                    reply = s.recv(1000)
                    if reply == b'\0\x04'+number.to_bytes(2, 'big'):
                        break
            return
        s.sendto(options, peer)
        data, number = b'', 1
        while True:
            packet = s.recv(1000)
            if packet[:4] != b'\0\x03'+number.to_bytes(2, 'big'):
                continue
            data += packet[4:]
            s.sendto(b'\0\x04'+packet[2:4], peer)
            number += 1
            if len(packet) < 452:
                self.files[name] = data
                return

    dropped = set()


def free_port():
    with socket.create_server(('127.0.0.1', 0)) as s:
        return s.getsockname()[1]


out = Path(sys.argv[1]).resolve()
forward = free_port()
server = Tftp()
server.start()
with tempfile.TemporaryDirectory() as folder, start(
        out, Path(folder), {'data': DATA},
        f'user,model=e1000,hostfwd=tcp:127.0.0.1:{forward}-:20001') as vm:
    try:
        exchange(vm)

        def expect(command, *texts):
            reply = exchange(vm, command)
            for text in texts:
                assert text in reply, (command, reply)
            print('PASS', command, flush=True)
            return reply

        exchange(vm, 'ping')
        expect('host '+HOST, b'10.0.2.2: 10.0.2.2')
        expect('ifconfig', b'enet0 address 10.0.2.15')
        expect('service telnet tcp', b'telnet/tcp: port 23')
        expect('service nothing tcp', b'service not found')
        expect('proto udp', b'udp: number 17')
        expect(f'wget -O /dd/web http://{HOST}:{tcp(http)}/x', b'Saved %d bytes' % len(DATA))
        assert b'differ' not in expect('cmp /dd/web /dd/data').lower()
        expect(f'tcpsend {HOST} /dd/data {tcp(collect)}')
        assert collect.done.wait(10) and collect.data == DATA

        vm.stdin.write(b'tcprecv /dd/recv\r')
        vm.stdin.flush()
        for _ in range(50):
            with socket.create_connection(('127.0.0.1', forward), timeout=10) as s:
                s.settimeout(0.3)
                try:
                    if s.recv(1) == b'':
                        continue        # nobody listens yet
                except TimeoutError:
                    pass
                except ConnectionError:
                    continue
                s.settimeout(10)
                s.sendall(DATA)
                break
        exchange(vm)
        assert b'differ' not in expect('cmp /dd/recv /dd/data').lower()

        port = server.request.getsockname()[1]
        for name, data in server.files.copy().items():
            expect(f'tftp {HOST} get {name} /dd/in {port}', b'%d bytes received' % len(data))
            expect(f'tftp {HOST} put /dd/in back {port}', b'%d bytes sent' % len(data))
            assert server.files['back'] == data
        expect(f'tftp {HOST} get missing /dd/none {port}', b'server error 1: no such file')
        assert b'none' not in exchange(vm, 'dir /dd')
        vm.stdin.write(f'telnet {HOST} {tcp(telnet)}\r'.encode())
        vm.stdin.flush()
        buffer = b''
        while b'name? ' not in buffer:
            buffer += vm.stdout.read1(200)
        vm.stdin.write(b'q9\r')
        vm.stdin.flush()
        reply = exchange(vm)
        assert b'hello \xff\n\nsecond line' in reply and b'closed by the server' in reply, reply
        assert telnet.replies == bytes([IAC, 253, 1, IAC, 252, 31])+b'q9\r\n', telnet.replies
        print('PASS telnet')
        expect('echo alive', b'alive')
    finally:
        vm.kill()
