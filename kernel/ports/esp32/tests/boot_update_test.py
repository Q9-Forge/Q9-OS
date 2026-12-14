"""Rotate real bootfiles and exercise fallback using disposable ESP32 flash."""
from contextlib import contextmanager
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT.parents[2]/'tools/image')]
from boot_inventory import check_boot_inventory
from common.serial_link import Link
from sync_esp32 import bootfile, sync
from flash_layout import PAGE, VOLUME_OFFSET, BANK_SIZE
from q9build.module_format import seal

build = ROOT/'build'
original = bootfile(build)[1]
length = int.from_bytes(original[4:8], 'little')
kernel = bytearray(original[:length])
kernel[22] += 1
candidate = bytes(seal(kernel)) + original[length:]


@contextmanager
def guest(image, marker):
    with subprocess.Popen([os.getenv('Q9E_QEMU', 'qemu-system-xtensa'), '-M', 'esp32',
            '-nographic', '-monitor', 'none', '-serial', 'stdio', '-drive',
            f'file={image},if=mtd,format=raw'], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            log = link.wait(b'q9$ ', 12)
            assert marker in log, log
            yield link
        finally:
            vm.terminate()


def shell(link, command):
    link.send(command.encode()+b'\r')
    return link.wait(b'q9$ ', 10, limit=16384).decode()


def install(link, data, marker):
    messages = []
    assert sync(link, [('Q9Boot', data)], True, messages.append) == (len(data), 1)
    assert marker in messages, messages
    check_boot_inventory(shell(link, 'ident /dd/Q9Boot'))
    check_boot_inventory(shell(link, 'ident /dd/Q9Boot.old'))
    assert 'retained' in shell(link, 'list /dd/local')


with tempfile.TemporaryDirectory() as folder:
    image = Path(folder)/'flash.bin'
    image.write_bytes((build/'q9esp32-flash.bin').read_bytes())
    with guest(image, b'Q9:P 0080') as link:
        shell(link, 'echo retained >/dd/local')
        # A correct wire CRC cannot make a truncated kernel bootable.
        try:
            sync(link, [('Q9Boot', candidate[:512])])
        except ValueError as error:
            assert "receiver replied 'E'" in str(error), error
            link.wait(b'q9$ ', 5)
        else:
            raise AssertionError('published truncated bootfile')
        assert 'Q9:P 0080' in shell(link, 'reboot')
        check_boot_inventory(shell(link, 'ident /dd/Q9Boot'))
        install(link, candidate, 'Q9:P 0180')
        assert sync(link, [('Q9Boot', candidate)]) == (0, 0)
    rotated = image.read_bytes()
    primary = VOLUME_OFFSET + PAGE + BANK_SIZE
    assert rotated[primary:primary+len(candidate)] == candidate
    assert rotated[2*PAGE:2*PAGE+len(original)] == original
    with guest(image, b'Q9:P 0180') as link:
        install(link, original, 'Q9:P 0080')
    # The first bank remains bootable even if a later module in the new
    # primary is damaged or the final directory rename never completed.
    damaged = bytearray(rotated)
    damaged[primary+len(candidate)-12] ^= 1
    image.write_bytes(damaged)
    with guest(image, b'Q9:B 0080') as link:
        install(link, candidate, 'Q9:P 0180')
    damaged = bytearray(rotated)
    root = int.from_bytes(damaged[VOLUME_OFFSET+8:VOLUME_OFFSET+11], 'big')
    fd = VOLUME_OFFSET+root*512
    directory = VOLUME_OFFSET+512*int.from_bytes(damaged[fd+16:fd+19], 'big')
    pos = damaged.index(b'Q9Boo\xf4', directory, directory+512)
    damaged[pos:pos+10] = b'Q9Boot.ne\xf7'
    image.write_bytes(damaged)
    with guest(image, b'Q9:B 0080') as link:
        assert 'retained' in shell(link,'list /dd/local')
    print('PASS boot rotation, cold restart, fallback, repair and interrupted rename')
