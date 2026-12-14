"""Exercise updates and software reset on an ephemeral ESP32 flash image."""
import os
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT.parents[2]/'tools/image')]
from common.serial_link import Link
from sync_esp32 import commands, sync
from common.sync_protocol import frame
from boot_inventory import check_boot_inventory

image = ROOT/'build/q9esp32-flash.bin'
with subprocess.Popen([os.getenv('Q9E_QEMU', 'qemu-system-xtensa'), '-M', 'esp32',
        '-nographic', '-monitor', 'none', '-serial', 'stdio', '-drive',
        f'file={image},if=mtd,format=raw,snapshot=on'],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
    try:
        link = Link(vm.stdout.fileno(), vm.stdin.fileno())
        def shell(cmd):
            link.send(cmd+b'\r')
            return link.wait(b'q9$ ', 15, limit=16384)
        assert b'Q9-OS/ESP32' in link.wait(b'q9$ ', 15)
        shell(b'echo keep >/dd/local')
        def start(name):
            link.send(b'ddsync\r')
            link.wait(b'Q9FIXED Q9SYNC1H', 10)
            link.send(frame(struct.pack('<III96s', 4, 1, 4, name)))

        for forbidden in (b'Q9Boot', b'q9boot', b'SYS/startup', b'CMDS/../Q9Boot', b'CMDS/test.old'):
            start(forbidden)
            assert link.byte(5) == ord('E'), forbidden
            link.wait(b'q9$ ', 5)
        files = dict(commands(ROOT/'build'))
        assert sync(link, list(files.items()), report=lambda _: None) == (0, 0)
        sample = [('CMDS/check', files['CMDS/echo'])]
        assert sync(link, sample)[1] == 1
        assert sync(link, sample) == (0, 0)
        # Exhaust retransmissions. Neither the destination nor SCF echo may change.
        start(b'CMDS/check')
        for request in b'BRRRR':
            assert link.byte(5) == request
            link.send(bytes(8))
        assert link.byte(5) == ord('E')
        link.wait(b'q9$ ', 5)
        assert b'ver\r' in shell(b'ver')
        assert sync(link, sample) == (0, 0)
        sample = [('CMDS/check', files['CMDS/ident'])]
        assert sync(link, sample, True)[1] == 1
        assert sync(link, sample) == (0, 0)
        assert b'keep' in shell(b'list /dd/local')
        assert b'Good CRC' in shell(b'ident /dd/CMDS/check')
        check_boot_inventory(shell(b'ident /dd/Q9Boot').decode())
        print('PASS ESP32 incremental sync and reset')
    finally:
        vm.terminate()
