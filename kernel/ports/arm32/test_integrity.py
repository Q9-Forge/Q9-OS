#!/usr/bin/env python3
"""Check the resident modules of a normal Pi Zero SD build in QEMU."""
from pathlib import Path
import sys
import tempfile

from test_hid import boot, expect
from resident_integrity import resident_snapshot, assert_resident_unchanged

repo = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(repo/'packaging'))
from release import fat

build = Path(sys.argv[1]).resolve()
sd_root = build/'rootfs/DD'
files = {path.relative_to(sd_root).as_posix(): path.read_bytes()
         for path in sd_root.rglob('*') if path.is_file()}


def check(vm, _):
    startup = expect(vm, b'q9$ ', timeout=45)
    assert b'Q9-OS/Pi Zero' in startup, startup

    def command(line):
        vm.stdin.write(line.encode() + b'\r')
        vm.stdin.flush()
        return expect(vm, b'q9$ ', timeout=25)

    before = resident_snapshot(command, transient_mdir=True)
    assert b'Error #' not in command('echo CRC_SD_OK >/dd/crctest')
    assert b'\r\nCRC_SD_OK\r\n' in command('list /dd/crctest')
    assert b'Error #' not in command('del /dd/crctest')
    assert b'Current total free RAM' in command('mfree')
    after = resident_snapshot(command, transient_mdir=True)
    assert_resident_unchanged(before, after)
    print(f'PASS all {len(after)} checked resident module CRCs on ARM32')


with tempfile.TemporaryDirectory(prefix='q9-crc-arm32-', dir='/tmp') as tmp:
    work = Path(tmp)
    disk = work/'sd.img'
    fat(files, work).rename(disk)
    with disk.open('ab') as image:
        image.truncate(4 << 30)
    (work/'kernel.elf').symlink_to(build/'kernel.elf')
    boot(work, check)
