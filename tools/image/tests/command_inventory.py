#!/usr/bin/env python3
"""Verify canonical command coverage and sysgo-only bootfiles in built images."""
import argparse
import json
import sys
import os
from pathlib import Path


def boot_programs(data):
    programs = []
    while data:
        size = int.from_bytes(data[4:8], 'little')
        assert 88 <= size <= len(data), 'invalid boot module size'
        name_offset = int.from_bytes(data[12:16], 'little')
        assert 88 <= name_offset < size
        name = data[name_offset:size].split(b'\0', 1)[0].decode()
        if data[19] == 15:
            assert name.lower() != 'dd', 'default disk must be an alias'
        if data[19] == 1:
            programs.append(name)
        data = data[size:]
    return programs


def rbf_commands(image):
    def number(offset, count):
        return int.from_bytes(image[offset:offset + count], 'big')

    def contents(fd):
        base = fd * 512
        result = bytearray()
        for offset in range(base + 16, base + 508, 5):
            count = number(offset + 3, 2)
            if not count:
                break
            first = number(offset, 3) * 512
            result.extend(image[first:first + count * 512])
        return result[:number(base + 9, 4)]

    def entries(fd):
        data = contents(fd)
        return {bytes(c & 127 for c in data[i:i + 29]).split(b'\0', 1)[0].decode():
                int.from_bytes(data[i + 29:i + 32], 'big')
                for i in range(0, len(data), 32) if data[i]}

    root = entries(number(8, 3))
    return set(entries(root['CMDS']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--x86', type=Path, required=True)
    parser.add_argument('--arm64', type=Path, required=True)
    parser.add_argument('--riscv64', type=Path, help='RV64 build with embedded boot modules')
    parser.add_argument('--esp32', type=Path, required=True)
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[3]
    tools = Path(os.environ.get('Q9_TOOLS_ROOT', repo.parent / 'Q9-Tools'))
    sys.path.insert(0, str(tools / 'ports/common'))
    from q9_commands import commands as tool_commands, inventory, unavailable
    manifest = tool_commands(native=True)
    owners = inventory()
    targets = {
        'x86': (rbf_commands((args.x86 / 'disk.img').read_bytes()), args.x86 / 'bootfile'),
        'arm64': ({p.name for p in (args.arm64 / 'rootfs/DD/CMDS').iterdir()}, args.arm64 / 'q9boot'),
        'esp32': (rbf_commands((args.esp32 / 'disk.img').read_bytes()), args.esp32 / 'Q9Boot'),
    }
    if args.riscv64:
        rv = args.riscv64
        modules = json.loads((rv/'bootmodules.json').read_text())
        image = b''.join((rv/'modules'/(name+'.mod')).read_bytes() for name in modules)
        targets['riscv64'] = ({p.name for p in (rv/'rootfs/DD/CMDS').iterdir()}, image)
    for target, (commands, bootfile) in targets.items():
        expected = set(tool_commands(native=target in ('arm64','riscv64')))
        assert expected <= commands, (target, expected - commands)
        assert 'q9sh' in commands and 'sysgo' not in commands, target
        assert boot_programs(bootfile if isinstance(bootfile,bytes) else bootfile.read_bytes()) == ['sysgo'], target
        print(f'PASS {target}: {len(expected)} canonical tools plus q9sh on disk; only sysgo in bootfile')
    print(f'Inventory: {len(manifest)} buildable tools, {len(unavailable())} explicitly unported tools, {len(owners)} source directories classified')


if __name__ == '__main__':
    main()
