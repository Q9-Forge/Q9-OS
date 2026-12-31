#!/usr/bin/env python3
"""Check sealed resident modules around x86 process, pipe and disk activity."""
from pathlib import Path
import subprocess
import sys

repo = Path(__file__).resolve().parents[4]
sys.path[:0] = [str(repo/'tools/image'/kind) for kind in ('common','x86')]
from resident_integrity import assert_resident_unchanged, resident_snapshot
from test_usb import exchange

build = Path(sys.argv[1]).resolve()
args = ['qemu-system-i386', '-machine', 'pc', '-cpu', 'qemu32', '-m', '64',
        '-kernel', str(build/'q9boot.elf'), '-initrd', str(build/'q9boot'),
        '-drive', f'file={build}/disk.img,if=ide,format=raw,snapshot=on',
        '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-no-reboot']
with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
    try:
        assert b'Q9-OS/x86' in exchange(vm)

        def command(line):
            reply = exchange(vm, line)
            print(reply.decode(errors='replace'), end='')
            assert b'Error #' not in reply and b'ended with status' not in reply, reply
            return reply

        before = resident_snapshot(command, transient_mdir=True)
        assert b'\nCRC_PIPE_OK\n' in command('echo CRC_PIPE_OK | /dd/CMDS/echo -z')
        command('echo CRC_RBF_OK >/dd/crctest')
        assert b'\nCRC_RBF_OK\n' in command('list /dd/crctest')
        command('del /dd/crctest')
        after = resident_snapshot(command, transient_mdir=True)
        assert_resident_unchanged(before, after)
        print(f'PASS all {len(after)} checked resident module CRCs after x86 process and disk exercises')
    finally:
        vm.kill()
