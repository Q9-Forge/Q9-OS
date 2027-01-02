"""Boot Q9 through UEFI and exercise four disks through one native AHCI driver."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

from test_disk import START, exchange, fat, prepare


DEVICES = ('dd', 'h1', 'h2', 'h3')


def disk_image(work, files):
    work.mkdir()
    disk = work / 'disk.raw'
    prepare(disk)
    with fat(files, work).open('rb') as src, disk.open('r+b') as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], 'little') * 512)
        dst.seek(START * 512)
        shutil.copyfileobj(src, dst)
    return disk


def check(build, firmware, variables, work):
    root = build / 'rootfs'
    boot_files = {path.relative_to(root).as_posix(): path.read_bytes()
                  for path in (root / 'Q9X64').rglob('*') if path.is_file()}
    esp = work / 'esp'
    loader = esp / 'EFI/BOOT/BOOTX64.EFI'
    loader.parent.mkdir(parents=True)
    shutil.copyfile(build / 'q9x64.efi', loader)
    nvram = work / 'nvram.fd'
    shutil.copyfile(variables, nvram)
    args = ['qemu-system-x86_64', '-machine', 'q35', '-cpu', 'max', '-m', '1024',
            '-nodefaults', '-device', 'VGA',
            '-drive', f'if=pflash,format=raw,readonly=on,file={firmware}',
            '-drive', f'if=pflash,format=raw,file={nvram}',
            '-drive', f'if=none,format=raw,file=fat:{esp},snapshot=on,id=esp',
            '-device', 'ide-hd,drive=esp,bus=ide.4,bootindex=1',
            '-display', 'none', '-serial', 'stdio',
            '-nic', 'user,model=e1000,restrict=on', '-no-reboot']
    for port, device in enumerate(DEVICES):
        files = dict(boot_files) if port == 0 else {}
        files['Q9X64/PORT'] = f'SATA port {port}\r'.encode()
        disk = disk_image(work / device, files)
        args += ['-drive', f'if=none,format=raw,file={disk},id=d{port}',
                 '-device', f'ide-hd,drive=d{port},bus=ide.{port}']

    events = work / 'trace-events'
    events.write_text('ide_bus_exec_cmd\nide_dma_cb\nahci_cmd_done\nahci_port_read\nahci_port_write\n')
    trace = work / 'ahci.trace'
    args += ['-trace', f'events={events},file={trace}']

    for write in (True, False):
        with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
            try:
                boot = exchange(vm, timeout=50)
                assert b'Q9-OS/x86-64 0.2' in boot and b'embedded x86-64 recovery' not in boot, boot
                modules = exchange(vm, 'mdir').split()
                assert modules.count(b'rbahci') == 1, modules
                assert not any(name.startswith(b'rbsata') for name in modules), modules

                for port, device in enumerate(DEVICES):
                    reply = exchange(vm, f'list /{device}/PORT')
                    assert f'SATA port {port}'.encode() in reply.splitlines(), reply
                    if write:
                        reply = exchange(vm, f'echo write-port-{port} >/{device}/WRITTEN')
                        assert b'error' not in reply.lower(), reply
                for port, device in enumerate(DEVICES):
                    reply = exchange(vm, f'list /{device}/WRITTEN')
                    assert f'write-port-{port}'.encode() in reply.splitlines(), reply
                # Opening another local service must still work with four disks attached.
                reply = exchange(vm, 'netstat')
                assert b'Frames RX' in reply, reply
                devices = exchange(vm, 'devs')
                assert any(row.lstrip().startswith(b'/net ') for row in devices.splitlines()), devices
            finally:
                vm.terminate()
                vm.wait(timeout=10)
    print('PASS one AHCI module, four independent SATA volumes, and persistent writes after reboot')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('firmware', type=Path)
    parser.add_argument('variables', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='q9-sata-ports-') as work:
        work = Path(work)
        try:
            check(args.build.resolve(), args.firmware.resolve(), args.variables.resolve(), work)
        except (AssertionError, RuntimeError, TimeoutError):
            trace = work / 'ahci.trace'
            if trace.exists():
                print('Last AHCI events:', *trace.read_text().splitlines()[-60:], sep='\n', flush=True)
            raise
