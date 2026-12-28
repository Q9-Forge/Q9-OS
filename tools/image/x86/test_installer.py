"""Boot only disposable QEMU files, including boot without the installer."""
from contextlib import contextmanager
from pathlib import Path
import os
import select
import socket
import subprocess
import sys
import tempfile
import time

from test_q9_volume import machine, prepare, outside, GUID, START
from test_usb import exchange, qmp
from internal_boot import build, plan


@contextmanager
def guest(disk, installer=None):
    if installer:
        vm = machine(disk,installer)
    else:
        vm = subprocess.Popen(['qemu-system-x86_64','-cpu','max','-m','512','-display','none',
            '-serial','stdio','-monitor','none','-no-reboot','-device','ich9-ahci,id=sata',
            '-drive',f'file={disk},if=none,format=raw,id=d',
            '-device','ide-hd,drive=d,bus=sata.0,bootindex=1','-nic','user,model=e1000',
            '-audiodev','none,id=a','-device','intel-hda','-device','hda-duplex,audiodev=a'],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        yield vm
    finally:
        vm.kill()
        vm.wait()


def command(vm,text,marker):
    print(text.split()[0:2] if text else 'Boot',flush=True)
    result=exchange(vm,text,timeout=180)
    assert marker in result, result[-450:]
    return result


def boot(vm):
    return command(vm, None, b'q9$ ')


def installer_prompt(vm):
    # Sysgo signs on at /term. The installer script opens a second shell
    # on /t0, where we verify the running command instead of a banner.
    command(vm, None, b'q9$ ')
    command(vm, 'install -?', b'Usage: install status')


def dialog(vm,steps,marker):
    for text,prompt in steps:
        vm.stdin.write(text.encode()+b'\r')
        vm.stdin.flush()
        data=bytearray()
        deadline=time.monotonic()+20
        while prompt not in data:
            assert select.select([vm.stdout],[],[],max(0,deadline-time.monotonic()))[0],data[-500:]
            block=os.read(vm.stdout.fileno(),4096)
            assert block and b'q9$ ' not in block,data[-500:]+block
            data.extend(block)
    return command(vm, 'YES', marker)


def check_map(disk, target, is64):
    code,files=build((target/'q9-usb.img').read_bytes(),native64=is64)
    with disk.open('rb') as f:
        mbr=f.read(512)
        def read(lba,count):
            if not lba:
                assert count==1
                return bytes(440)+mbr[440:]
            f.seek(lba*512)
            return f.read(count*512)
        _,expected=plan(read,disk.stat().st_size//512,GUID,code,files)
        assert expected==mbr, 'Installer sector map disagrees with independent BIOS planner'


def test(installer,target,disk,is64):
    prepare(disk)
    before=outside(disk)
    def check_guard(blank=False):
        left,right=outside(disk)
        assert left[440:]==before[0][440:] and right==before[1]
        if blank:
            assert left==before[0]
    suffix=' '+str(GUID)
    with guest(disk,installer) as vm:
        installer_prompt(vm)
        command(vm,'install status',str(GUID).encode())
        command(vm,'install fresh invalid',b'Stopped at partition ID')
        check_guard(True)
        command(vm,'q9format'+suffix,b'FAT32 mounted')
        command(vm,'install fresh\r2',b'Cancelled. No changes made.')
        command(vm,'install fresh\r1\rno',b'Cancelled. No changes made.')
        assert b'No installed bootfile' in command(vm,'install status',str(GUID).encode())
        check_guard(True)
        dialog(vm,[('install',b'Choice? '),('1',b'Select eligible target'),('1',b'Type YES')],b'Installation verified.')
        command(vm,'install fresh',b'Fresh unavailable')
        command(vm,'install verify'+suffix,b'Installation verified.')
    check_guard()
    check_map(disk,target,is64)
    print('PASS disk map and neighboring partitions',flush=True)
    with guest(disk) as vm:
        boot=command(vm,None,b'Q9-OS/x86-64 0.2' if is64 else b'Q9-OS/x86 0.1')
        assert b'recovery' not in boot,boot
        command(vm,'mdir',b'kernel')
        command(vm,'mfree',b'Current total free RAM')
        command(vm,'dir /dd',b'CMDS')
        command(vm,'echo persisted >/dd/proof',b'q9$ ')
    print('PASS disk-only boot',flush=True)
    root='/h0/Q9X64' if is64 else '/h0'
    with guest(disk,installer) as vm:
        installer_prompt(vm)
        command(vm,'list '+root+'/proof',b'persisted')
        command(vm,'install rollback'+suffix,b'Rollback verified.')
        command(vm,'list '+root+'/proof',b'persisted')
    check_guard(True)
    print('PASS rollback and user file preservation',flush=True)
    with guest(disk,installer) as vm:
        installer_prompt(vm)
        command(vm,'install fresh'+suffix,b'Installation verified.')
        command(vm,'echo local >-'+root+'/startup',b'q9$ ')
        command(vm,'install rollback'+suffix,b'Rollback verified.')
        assert b'startup' not in command(vm,'dir '+root,b'Directory')
    check_guard(True)
    print('PASS rollback after a local startup edit',flush=True)


def interrupted(installer,disk):
    prepare(disk)
    guard=outside(disk)
    suffix=' '+str(GUID)
    with guest(disk,installer) as vm:
        installer_prompt(vm)
        command(vm,'q9format'+suffix,b'FAT32 mounted')
        vm.stdin.write(('install fresh'+suffix+'\r').encode())
        vm.stdin.flush()
        data=bytearray()
        deadline=time.monotonic()+120
        while b'Rollback record verified' not in data:
            assert select.select([vm.stdout],[],[],max(0,deadline-time.monotonic()))[0],data
            part=os.read(vm.stdout.fileno(),4096)
            assert part and b'Stopped' not in part,part
            data.extend(part)
        # The journal has been closed and read back. Remove power during staging.
        time.sleep(.2)
    assert outside(disk)==guard
    with guest(disk,installer) as vm:
        installer_prompt(vm)
        command(vm,'install status',b'Rollback record present')
        command(vm,'install fresh'+suffix,b'Stopped at /h0/q9undo.bin')
        command(vm,'install rollback'+suffix,b'Rollback verified.')
        assert b'q9undo.bin' not in command(vm,'dir /h0',b'Directory')
    assert outside(disk)==guard
    print('PASS interruption during staging and rollback',flush=True)


def text_keyboard(installer, disk):
    """Limit VGA memory so VBE cannot provide the graphical console."""
    prepare(disk)
    monitor = disk.parent/'monitor'
    cells = disk.parent/'cells'
    for usb in (True, False):
        devices = ['-device', 'usb-kbd,bus=xhci.0'] if usb else []
        with machine(disk, installer, '-vga', 'none', '-device', 'VGA,vgamem_mb=1',
                     '-qmp', f'unix:{monitor},server=on,wait=off', *devices, xhci=True) as vm:
            try:
                exchange(vm, timeout=45)
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(5)
                    sock.connect(str(monitor))
                    with sock.makefile('rwb') as stream:
                        execute = qmp(stream)
                        time.sleep(1)  # Allow HID enumeration after the serial prompt.
                        for key in 'install status':
                            code = 'spc' if key == ' ' else key
                            execute('send-key', keys=[dict(type='qcode', data=code)],
                                    **{'hold-time': 70})
                            time.sleep(.18)
                        execute('pmemsave', val=0xb8000, size=4000, filename=str(cells))
                        text = cells.read_bytes()[::2]
                        assert b'q9$ install status' in text, text[:240]
                        print('PASS VGA text input', 'USB' if usb else 'PS/2', flush=True)
            finally:
                vm.kill()


def maintenance(installer,target,disk,is64):
    prepare(disk)
    guard=outside(disk)
    root='/h0/Q9X64' if is64 else '/h0'
    suffix=' '+str(GUID)
    with guest(disk,installer) as vm:
        installer_prompt(vm)
        command(vm,'q9format'+suffix,b'FAT32 mounted')
        command(vm,'install fresh'+suffix,b'Installation verified.')
        command(vm,'install finalize'+suffix,b'Installation finalized.')
        for path in ('/startup','/SYS/setup.cfg','/myfile'):
            command(vm,'echo local >-'+root+path,b'q9$ ')
            command(vm,'list '+root+path,b'local')
        command(vm,'echo damaged >-'+root+'/CMDS/echo',b'q9$ ')
        command(vm,'install verify'+suffix,b'Stopped at '+root.encode()+b'/CMDS/echo')
        command(vm,'install repair'+suffix,b'Installation verified.')
        command(vm,'install verify'+suffix,b'Installation verified.')
        command(vm,'install rollback'+suffix,b'Rollback verified.')
        command(vm,'list '+root+'/CMDS/echo',b'damaged')
        dialog(vm,[('install upgrade',b'Select eligible target'),('1',b'Type YES')],b'Installation verified.')
        command(vm,'install finalize'+suffix,b'Installation finalized.')
        command(vm,'install verify'+suffix,b'Installation verified.')
        for path in ('/startup','/SYS/setup.cfg','/myfile'):
            command(vm,'list '+root+path,b'local')
    check_map(disk,target,is64)
    left,right=outside(disk)
    assert guard[0][440:]==left[440:] and guard[1]==right
    print('PASS repair, rollback, upgrade, finalize, local configuration',flush=True)


def invalid(installer,disk):
    for failure in ('overlap','backup','type','duplicate','foreign'):
        prepare(disk,failure)
        if failure=='foreign':
            with disk.open('r+b') as f:
                f.write(b'foreign loader')
        guard=outside(disk)
        with guest(disk,installer) as vm:
            installer_prompt(vm)
            command(vm,'install fresh '+str(GUID),b'Stopped at disk')
        assert outside(disk)==guard
        with disk.open('rb') as f:
            f.seek(START*512)
            assert f.read(512)==bytes(512)
        print('PASS refused',failure,flush=True)


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as folder:
        installer=Path(sys.argv[1]).resolve()/'q9-usb.img'
        target=Path(sys.argv[2]).resolve()
        disk=Path(folder)/'virtual.raw'
        native='--native64' in sys.argv
        if '--text-keyboard' in sys.argv:
            text_keyboard(installer,disk)
        elif '--interrupted' in sys.argv:
            interrupted(installer,disk)
        elif '--maintenance' in sys.argv:
            maintenance(installer,target,disk,native)
        elif '--invalid' in sys.argv:
            invalid(installer,disk)
        else:
            test(installer,target,disk,native)
