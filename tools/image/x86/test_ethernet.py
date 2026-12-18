"""Smoke-test a recovery USB image with and without an emulated Intel NIC."""
from pathlib import Path
import re
import subprocess
import sys
import time

from test_usb import exchange


def check(image, adapter):
    args = ['qemu-system-i386', '-machine', 'pc', '-m', '64', '-usb',
            '-drive', f'if=none,id=stick,format=raw,readonly=on,file={image}',
            '-device', 'usb-storage,drive=stick,bootindex=1',
            '-display', 'none', '-monitor', 'none', '-serial', 'stdio',
            '-nic', adapter, '-no-reboot']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as vm:
        try:
            boot = exchange(vm)
            if adapter == 'none':
                assert b'no supported adapter ready' in boot
                assert b'/r0' in exchange(vm, 'pwd')
                return
            assert b'Q9-OS/x86 q9sh ready' in boot and b'netd started' not in boot
            deadline = time.monotonic() + 15
            while b'enet0 address 10.0.2.15' not in exchange(vm, 'ifconfig'):
                if time.monotonic() >= deadline:
                    raise TimeoutError('QEMU DHCP lease')
                time.sleep(.5)
            for number in (1, 2):
                assert f'Gateway reply #{number} '.encode() in exchange(vm, 'ping')
            assert re.search(rb'Frames +RX [1-9]\d* +TX [1-9]', exchange(vm, 'netstat -s'))
        finally:
            vm.terminate()


if __name__ == '__main__':
    image = Path(sys.argv[1]).resolve(strict=True)
    for nic in ('none', 'user,model=e1000'):
        check(image, nic)
        print('Passed', nic, flush=True)
