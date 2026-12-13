"""Raw, binary-safe host link for Q9 serial tools."""
from contextlib import contextmanager
import os
import select
import termios
import time
import tty


class Link:
    def __init__(self, reader, writer):
        self.reader, self.writer = reader, writer
        self.buffer = bytearray()

    def send(self, data):
        while data:
            if not select.select([], [self.writer], [], 5)[1]:
                raise TimeoutError('serial write stalled')
            count = os.write(self.writer, data)
            if not count:
                raise EOFError('serial connection closed')
            data = data[count:]

    def byte(self, timeout=45):
        if not self.buffer:
            if timeout <= 0 or not select.select([self.reader], [], [], timeout)[0]:
                raise TimeoutError('no response from Q9')
            self.buffer.extend(os.read(self.reader, 4096))
            if not self.buffer:
                raise EOFError('serial connection closed')
        return self.buffer.pop(0)

    def wait(self, marker, timeout, limit=4096):
        end = time.monotonic() + timeout
        buf = bytearray()
        while not buf.endswith(marker):
            buf.append(self.byte(end - time.monotonic()))
            if len(buf) > limit:
                del buf[:limit // 2]
        return bytes(buf)


@contextmanager
def serial_link(port):
    fd = os.open(port, os.O_RDWR | os.O_NONBLOCK | os.O_NOCTTY)
    try:
        saved = termios.tcgetattr(fd)
        try:
            tty.setraw(fd)
            attrs = termios.tcgetattr(fd)
            attrs[2] = termios.CLOCAL | termios.CREAD | termios.CS8
            attrs[4] = attrs[5] = termios.B115200
            termios.tcsetattr(fd, termios.TCSAFLUSH, attrs)
            yield Link(fd, fd)
        finally:
            termios.tcsetattr(fd, termios.TCSANOW, saved)
    finally:
        os.close(fd)
