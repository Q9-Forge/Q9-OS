#!/usr/bin/env python3
"""Boot a disposable x86 image with the parameter-block attachment regression."""
from pathlib import Path
import os
import selectors
import struct
import subprocess
import sys
import time

repo = Path(__file__).resolve().parents[4]
out = Path(sys.argv[1]).resolve()
sys.path[:0] = [str(repo/'tools'), str(repo/'tools/image/x86'), str(repo/'tools/image/common')]
from q9build.module_format import trailer
from private_program import build

source = Path(__file__).with_suffix('.c')
build('attcheck', [source], out, out/'test-cmds', direct=True)

def descriptor(module, name, break_driver=False):
    data = bytearray((out/'cfg'/module).read_bytes())
    offset = struct.unpack_from('<I', data, 12)[0]
    assert len(name) == len(module) and data[offset:offset+len(module)] == module.encode()
    data[offset:offset+len(module)] = name.encode()
    if break_driver:
        entry = struct.unpack_from('<I', data, 36)[0]
        driver = struct.unpack_from('<I', data, entry+16)[0]
        data[driver] = ord('x')
    data[-3:] = trailer(data[:-3])
    return data

stream = out/'attachment-test.q9boot'
stream.write_bytes((out/'q9boot').read_bytes() + descriptor('null','badx',True) +
                   descriptor('h0','d0') + (out/'test-cmds/attcheck').read_bytes())
cmd = ['qemu-system-i386','-machine','pc','-cpu','qemu32','-m','64',
       '-kernel',str(out/'q9boot.elf'),'-initrd',str(stream),'-display','none','-serial','stdio',
       '-drive',f'file={out}/disk.img,if=ide,format=raw,snapshot=on','-monitor','none']
with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT) as vm:
    selector = selectors.DefaultSelector()
    selector.register(vm.stdout,selectors.EVENT_READ)
    log = bytearray()
    def expect(marker,start=0):
        deadline = time.monotonic()+25
        while marker not in log[start:]:
            left = deadline-time.monotonic()
            if left<=0 or not selector.select(left):
                raise AssertionError(bytes(log))
            chunk = os.read(vm.stdout.fileno(),4096)
            if not chunk:
                raise AssertionError(bytes(log))
            log.extend(chunk)
    def command(line):
        start = len(log)
        vm.stdin.write(line.encode() + b'\r')
        vm.stdin.flush()
        expect(b'q9$ ', start)
        return bytes(log[start:])

    try:
        expect(b'q9$ ')
        proof = command('attcheck')
        assert b'PASS parameter-block device attachment rollback and console, pipe, disk reattach' in proof, proof
        print(bytes(log).decode(errors='replace'))
    finally:
        vm.terminate()
        selector.close()
