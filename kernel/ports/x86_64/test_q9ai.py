"""Drive the AI console on the FAT32 desktop disk with a scripted bridge."""
from pathlib import Path
import os
import re
import select
import socket
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disk_machine import start
from test_usb import exchange

EOT, ENQ, ACK, NAK = b'\x04', b'\x05', b'\x06', b'\x15'
show = '-v' in sys.argv
out = Path(sys.argv[1]).resolve()
with socket.create_server(('127.0.0.1', 0)) as s:
    forward = s.getsockname()[1]


def screen(vm, pattern, seconds=15):
    """Collect terminal output up to a pattern."""
    data, end = b'', time.monotonic()+seconds
    while time.monotonic() < end:
        if select.select([vm.stdout], [], [], 0.2)[0]:
            data += os.read(vm.stdout.fileno(), 4096)
            if re.search(pattern, data):
                if show:
                    print(data)
                return data
    raise AssertionError((pattern, data))


def keys(vm, data):
    vm.stdin.write(data)
    vm.stdin.flush()


def connect(greeting):
    """Connect as the bridge does: again and again until q9ai answers."""
    for _ in range(100):
        s = socket.create_connection(('127.0.0.1', forward), timeout=10)
        try:
            s.settimeout(1)
            if not greeting:
                s.recv(1, socket.MSG_PEEK)
                raise AssertionError('unexpected data')
            if s.recv(1, socket.MSG_PEEK):
                s.settimeout(15)
                assert receive(s, b'\n') == greeting
                return s
        except TimeoutError:
            if not greeting:
                return s
        except ConnectionError:
            pass
        s.close()
        time.sleep(0.1)
    raise AssertionError('no connection')


def receive(s, end):
    data = b''
    while not data.endswith(end):
        part = s.recv(1)
        assert part, data
        data += part
    return data


def gate(vm, s, request, prompt, key):
    s.sendall(ENQ+request+EOT)
    screen(vm, prompt)
    keys(vm, key)
    reply = receive(s, EOT)
    print('PASS gate', request[:40], key, reply[:60], flush=True)
    return reply


with tempfile.TemporaryDirectory() as folder, start(
        out, Path(folder), {'note': b'first line\rsecond line\r'},
        f'user,model=e1000,hostfwd=tcp:127.0.0.1:{forward}-:2099') as vm:
    try:
        exchange(vm)
        exchange(vm, 'ping')
        keys(vm, b'q9ai\r')
        s = connect(b'/hello\n')
        s.sendall(b'[bridge ready]\r'+EOT)
        screen(vm, rb'\[bridge ready\]')
        print('PASS start', flush=True)

        # A question with an umlaut, removed by one backspace and typed again
        keys(vm, 'Grüß ü\b\b dich\r'.encode())
        assert receive(s, b'\n').decode() == 'Grüß dich\n'
        assert gate(vm, s, b'EXEC echo one; echo two\r', rb'Shell !: echo one; echo two', b'y').split() == \
            [ACK+b'one', b'two', EOT]
        assert gate(vm, s, b'EXEC del /dd/note\r', rb'del /dd/note', b'n')[:1] == NAK
        assert gate(vm, s, b'READ /dd/note\r', rb'Lesen: /dd/note', b'y') == ACK+b'first line\rsecond line\r'+EOT
        assert gate(vm, s, b'READ /dd/none\r', rb'Lesen: /dd/none', b'y').endswith(b'(Error #216)\n'+EOT)
        assert gate(vm, s, b'EXEC cat\r', rb'Shell !: cat', b'y')[:1] == ACK      # finds no input
        assert gate(vm, s, b'EXEC cd /dd/CMDS\r', rb'cd /dd/CMDS', b'y')[:1] == ACK
        assert b'/dd/CMDS' in gate(vm, s, b'EXEC pwd\r', rb'Shell !: pwd', b'y')
        body = b'text '*300
        assert gate(vm, s, b'WRITE /dd/made\r'+body, rb'/dd/made \(1500 B\)', b'y')[:1] == ACK
        s.sendall('Schöne Grüße\r'.encode()+EOT)
        screen(vm, 'Schöne Grüße'.encode())

        # The shell half of the window
        keys(vm, b'\techo local\r')
        screen(vm, rb'echo local\s*local')
        keys(vm, b'\t')
        print('PASS shell half', flush=True)

        # The bridge comes back after a lost connection
        s.close()
        time.sleep(1)
        s = connect(None)
        s.settimeout(15)
        keys(vm, b'again\r')
        assert receive(s, b'\n') == b'again\n'
        s.sendall(b'back\r'+EOT)
        screen(vm, rb'back')
        keys(vm, b'/quit\r')
        screen(vm, rb'(?s)beendet.*q9\$ ')
        assert s.recv(1) == b''
        print('PASS reconnect and end', flush=True)
        reply = exchange(vm, 'cat /dd/made')
        assert body.strip() in reply, reply
        assert b'q9ai.out' not in exchange(vm, 'dir /dd')
        assert b'alive' in exchange(vm, 'echo alive')
        print('PASS files')
    finally:
        vm.kill()
