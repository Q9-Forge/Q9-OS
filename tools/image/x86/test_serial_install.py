"""Exercise Q9 serial updates on a writable copy of a USB image in QEMU."""
from contextlib import contextmanager
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

from serial_install import BLOCK, HELLO, Link, install, validate


@contextmanager
def boot(stick):
    args = ['qemu-system-i386', '-m', '128', '-usb', '-drive',
            f'if=none,id=u,format=raw,file={stick}', '-device', 'usb-storage,drive=u,bootindex=1',
            '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-no-reboot']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            yield Link(vm.stdout.fileno(), vm.stdin.fileno())
        finally:
            vm.terminate()


def changed(image):
    data = bytearray(image)
    offset = data.index(b'Welcome to Q9-OS/x86', 32768, 4194304)
    data[offset:offset + 7] = b'Updated'
    index = (offset - 32768) // BLOCK
    pos = 32768 + index * BLOCK
    struct.pack_into('<I', data, 16400 + index * 4, zlib.crc32(data[pos:pos + BLOCK]))
    struct.pack_into('<I', data, 17404, zlib.crc32(data[16384:17404]))
    return data, index


def motd(link, word):
    link.send(b'list /dd/SYS/motd\r')
    result = link.wait(b'q9$ ', 10)
    assert word in result, result


def test(stick, original):
    stick.write_bytes(original)
    image, index = changed(original)
    header, blocks = validate(image)
    with boot(stick) as link:
        link.wait(HELLO, 20)
        link.send(b'Q9UP')
        assert link.byte() == ord('M')
        link.send(header)
        assert link.byte() == ord('B') and link.byte() == index
        link.send(blocks[index][:100])
    with boot(stick) as link:
        link.wait(b'q9$ ', 20)
        motd(link, b'Welcome')
    print('PASS interrupted transfer boots original image')
    with boot(stick) as link:
        link.wait(HELLO, 20)
        link.send(b'Q9UP')
        assert link.byte() == ord('M')
        link.send(header)
        for _ in range(3):
            assert link.byte() == ord('B') and link.byte() == index
            link.send(bytes(BLOCK))
        assert link.byte() == ord('E')
        link.wait(b'q9$ ', 20)
        motd(link, b'Welcome')
    print('PASS corrupt transfer rejected after three attempts')
    with boot(stick) as link:
        assert install(link, image, 20) == 1
        motd(link, b'Updated')
    with boot(stick) as link:
        assert install(link, image, 20) == 0
        motd(link, b'Updated')
    print('PASS persistent delta update and identical-image skip')
    with stick.open('r+b') as disk:
        disk.seek(4194304 + index * BLOCK)
        disk.write(bytes(BLOCK))
    with boot(stick) as link:
        link.wait(b'q9$ ', 20)
        motd(link, b'Welcome')
    print('PASS corrupt installed block falls back to previous bank')
    with boot(stick) as link:
        assert install(link, image, 20) == 1
        motd(link, b'Updated')
    with boot(stick) as link:
        assert install(link, original, 20) == 0
        motd(link, b'Welcome')
    print('PASS bank reuse and rollback')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        test(Path(work) / 'usb.img', Path(sys.argv[1]).read_bytes())
