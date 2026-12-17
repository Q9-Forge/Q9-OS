"""Two authenticated Q9 lab shells. Traffic is plaintext. Use a trusted LAN."""
import argparse
import contextlib
import hmac
import os
from pathlib import Path
import secrets
import select
import shlex
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import tty
from test_tcp_echo import bootstrap, receive

OPEN, DATA, CLOSE = 1, 2, 3
HEADER = struct.Struct('!BBIH')
HANDOFF = struct.Struct('!32sBII')


class Session:
    def __init__(self, sock, key, unit, tx=0, rx=0):
        self.sock, self.key, self.unit = sock, key, unit
        self.tx, self.rx = tx, rx

    def send(self, kind, data=b''):
        if len(data)>400 or self.tx>=0xffffffff:
            raise ValueError('invalid frame')
        raw = HEADER.pack(self.unit, kind, self.tx, len(data)) + data
        self.sock.sendall(raw + hmac.digest(self.key, raw, 'sha256'))
        self.tx += 1

    def read(self):
        raw = receive(self.sock, HEADER.size)
        channel, kind, seq, size = HEADER.unpack(raw)
        if (channel!=128+self.unit or seq!=self.rx or seq>=0xffffffff or size>400
                or kind not in (OPEN,DATA,CLOSE) or bool(size)!=(kind==DATA)
                or (kind==OPEN)!=(seq==0)):
            raise ValueError('invalid frame')
        data = receive(self.sock, size)
        tag = receive(self.sock, 32)
        if not hmac.compare_digest(tag, hmac.digest(self.key, raw+data, 'sha256')):
            raise ValueError('authentication failed')
        self.rx += 1
        return kind, data

    def prompt(self):
        output = bytearray()
        while len(output)<4096:
            kind, data = self.read()
            if kind!=DATA:
                break
            output.extend(data)
            if output.endswith(b'q9$ '):
                return output
        raise ValueError('missing prompt')

    def interactive(self):
        if not os.isatty(0):
            raise ValueError('Terminal required')
        print('Q9 shell', self.unit+1, '  |  Signed plaintext on trusted LAN  |  Ctrl-] disconnects')
        print('q9$ ', end='', flush=True)
        saved = termios.tcgetattr(0)
        try:
            tty.setraw(0)
            while True:
                readable, _, _ = select.select([self.sock,0],[],[])
                if self.sock in readable:
                    kind,data = self.read()
                    if kind==CLOSE:
                        self.sock.shutdown(socket.SHUT_WR)
                        break
                    sys.stdout.buffer.write(data)
                    sys.stdout.buffer.flush()
                if 0 in readable:
                    data = os.read(0,400)
                    if not data or b'\x1d' in data:
                        self.send(CLOSE)
                        break
                    self.send(DATA,data)
        finally:
            termios.tcsetattr(0,termios.TCSADRAIN,saved)
            print('\r\nQ9 session ended.')


def handoff(session):
    # Transfer a connected socket and current counters directly to a new
    # Terminal process. Only the private directory name appears in argv.
    with tempfile.TemporaryDirectory(prefix='q9term-',dir='/tmp') as folder:
        address = str(Path(folder)/'channel')
        with socket.socket(socket.AF_UNIX) as listener:
            listener.bind(address)
            listener.listen(1)
            listener.settimeout(45)
            command = Path(folder)/'Q9.command'
            cmd = shlex.join([sys.executable,str(Path(__file__).resolve()),'--attach',address])
            command.write_text('#!/bin/sh\nexec '+cmd+'\n')
            command.chmod(0o700)
            subprocess.run(['open','-a','Terminal',str(command)],check=True)
            conn,_ = listener.accept()
            with conn:
                conn.settimeout(10)
                state = HANDOFF.pack(session.key,session.unit,session.tx,session.rx)
                if socket.send_fds(conn,[state],[session.sock.fileno()])!=len(state):
                    raise OSError('incomplete terminal handoff')
                if conn.recv(1)!=b'Y':
                    raise OSError('no terminal acknowledgment')


def attach(address):
    with socket.socket(socket.AF_UNIX) as conn:
        conn.connect(address)
        state,fds,_,_ = socket.recv_fds(conn,HANDOFF.size,1)
        if len(fds)!=1:
            raise ValueError('missing socket')
        state += receive(conn,HANDOFF.size-len(state))
        with socket.socket(fileno=fds[0]) as sock:
            session = Session(sock,*HANDOFF.unpack(state))
            sock.settimeout(30)
            conn.sendall(b'Y')
            conn.close()
            session.interactive()


def verify(sessions):
    for s in sessions:
        s.sock.settimeout(20)
        s.send(OPEN)
    for s in sessions:
        if s.read()[0]!=OPEN:
            raise ValueError('no open acknowledgment')
        s.prompt()
    markers = [b'Q9LAB'+secrets.token_hex(5).encode() for _ in sessions]
    for s,marker in zip(sessions,markers):
        s.send(DATA,b'echo '+marker+b'\r')
    for s,marker in zip(sessions,markers):
        reply = s.prompt()
        if b'\n'+marker+b'\r' not in reply or markers[1-s.unit] in reply:
            raise ValueError('wrong shell response')
    print('PASS two independent authenticated Q9 shell commands',flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port')
    parser.add_argument('--interface')
    parser.add_argument('--ram',type=Path)
    parser.add_argument('--attach',help=argparse.SUPPRESS)
    parser.add_argument('--windows',action='store_true',help='open the verified shells in macOS Terminal')
    args = parser.parse_args()
    if args.attach:
        return attach(args.attach)
    if not (args.port and args.interface and args.ram):
        parser.error('--port, --interface and --ram required')
    key = secrets.token_bytes(32)
    connect = bootstrap(args,19010,key)
    with contextlib.ExitStack() as stack:
        sessions = [Session(stack.enter_context(connect()),key,i) for i in range(2)]
        verify(sessions)
        for s in sessions:
            if args.windows:
                handoff(s)
                print('Connected Terminal window',s.unit+1,flush=True)
            else:
                s.send(DATA,b'exit\r')
                while s.read()[0]!=CLOSE:
                    pass
                s.sock.shutdown(socket.SHUT_WR)
        if not args.windows:
            print('PASS both shells exited')


if __name__=='__main__':
    try:
        main()
    except (ValueError, OSError, EOFError, subprocess.CalledProcessError) as error:
        raise SystemExit('Terminal check failed: '+type(error).__name__) from None
