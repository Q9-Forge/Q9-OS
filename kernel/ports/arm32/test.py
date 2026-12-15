"""Test both boot formats and the diagnostic monitor on QEMU's ARM1176."""
from pathlib import Path
import os
import subprocess
import sys
import struct
from test_windows import check_windows
from test_hid import check_hid, expect
from pack_module import package, ELF32

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2] / 'tools/image'))
import update_tool

out = here / Path(os.getenv('Q9_ARM32_OUT', 'build'))
subprocess.run(['sh', 'build.sh'], cwd=here, check=True)


def check_module():
    raw = (out / 'picprobe.elf').read_bytes()
    elf = ELF32(raw, 40)
    assert package(raw, 'picprobe') == (out / 'picprobe.mod').read_bytes()
    # Corrupt the machine, entry, relocation type, GOT offset and pointer target.
    rel = elf.by_name['.rel.text'][4]
    got = struct.unpack_from('<I', raw, rel)[0] + elf.by_name['.text'][4]
    pointer = struct.unpack_from('<I', raw, elf.by_name['.rel.data'][4])[0]
    data = elf.by_name['.data']
    for at, value in [(18, 183), (24, 0), (rel+4, 2), (got, 3),
                      (pointer-data[3]+data[4], 0xffffffff)]:
        bad = bytearray(raw)
        struct.pack_into('<I' if at not in (18, rel+4) else '<B', bad, at, value)
        try:
            package(bad, 'picprobe')
        except ValueError:
            continue
        raise AssertionError(f'accepted damaged ARM module at {at}')
    print('ARM32 ELF and relocation rejection tests passed')


check_module()


subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                'test_power.c', '-o', str(out / 'test_power')], cwd=here, check=True)
subprocess.run([str(out / 'test_power')], cwd=here, check=True)

class Monitor(update_tool.Serial):
    """Use the production sender against QEMU's UART on two pipes."""
    def __init__(self, vm):
        self.fd = vm.stdout.fileno()
        self.writer = vm.stdin
        self.buffer = bytearray()

    def write(self, data):
        self.writer.write(data)
        self.writer.flush()


def test_update(vm):
    link = Monitor(vm)
    packet = (out / 'q9zero.q9u').read_bytes()
    image = update_tool.validate(packet)
    assert image == (out / 'kernel.img').read_bytes()
    for bad in (image[:63], bytes(64), image[:-1] + b'x' + bytes(0xf0000)):
        try:
            update_tool.package(bad, 0)
        except ValueError:
            continue
        raise AssertionError('accepted invalid Zero image')
    for failure in ('board', 'crc', 'commit'):
        link.write(b'update\r')
        link.expect(b'Q9UPDATE READY 1')
        if failure == 'board':
            other = update_tool.package(bytes.fromhex('df4f03d5') + bytes(60))
            link.write(other[:32])
        else:
            sample = update_tool.package(image[:128], 0)
            link.write(sample[:32])
            link.expect(b'Q9UPDATE SEND')
            link.write(sample[32:-1] + bytes([sample[-1] ^ (failure == 'crc')]))
            link.expect(b'Q9UPDATE NEXT')
            if failure == 'commit':
                link.expect(b'Q9UPDATE VERIFIED')
                link.write(b'STOP\n')
        link.expect(b'Q9UPDATE ERROR')
        link.write(b'status\r')
        link.expect(b'zero> status')
    link.write(b'update\r')
    update_tool.transfer(link, packet)
    link.expect(b'ARM32 kernel test PASS')
    link.expect(b'USB controller ready')
    link.write(b'status\r')
    link.expect(b'zero> status')
    print('RAM update rejection, transfer, restart and monitor passed')


for boot in (['-kernel', str(out / 'kernel.elf')],
             ['-device', f'loader,file={out / "kernel.img"},addr=0x8000,cpu-num=0,force-raw=on']):
    cmd = ['qemu-system-arm', '-M', 'raspi0', '-display', 'none', '-serial', 'stdio', *boot]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, cwd=here) as vm:
        try:
            output = expect(vm, b'zero> ')
            for marker in (b'Q9-OS/ARM32', b'ARM32 Q$Time', b'argument 51390042', b'ARM32 kernel test PASS', b'USB controller ready',
                           b'USB link stage 1'):
                if marker not in output:
                    raise SystemExit(f'{boot}: missing {marker!r}')
            for request, reply in [(b'help', b'echo TEXT'), (b'pic', b'ARM32 PIC PASS'), (b'status', b'arena free'),
                                   (b'echo Q8\x7f9', b'\r\nQ9\r\n'),
                                   (b'abc\x03', b'zero> ')]:
                vm.stdin.write(request + (b'' if request.endswith(b'\x03') else b'\r\n'))
                vm.stdin.flush()
                if reply not in expect(vm, b'zero> '):
                    raise SystemExit(f'{boot}: bad response for {request!r}')
            if boot[0] == '-device':
                def command(line):
                    vm.stdin.write(line + b'\r')
                    vm.stdin.flush()
                    return expect(vm, b'zero> ')
                check_windows(command)
                test_update(vm)
        finally:
            vm.terminate()
            vm.communicate(timeout=3)

check_hid(expect, (out / 'kernel.img').read_bytes(), out/'rootfs/DD')
