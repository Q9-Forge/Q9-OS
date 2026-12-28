"""Exercise the isolated native root, disk loader and fallback with no real disk."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'packaging'))
sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools'))
from release import fat
from test_q9_volume import prepare, START, outside
from test_usb import exchange


def test(out, work, source):
    disk = work/'disk.raw'
    root = out/'rootfs/Q9X64'
    tree = {p.relative_to(root.parent).as_posix():p.read_bytes()
            for p in root.rglob('*') if p.is_file()}
    primary = tree['Q9X64/q9boot']
    # A valid backup must win over a truncated stream. Ignore an uncommitted stage.
    if source == 'invalid-shim':
        from q9build.module_format import seal
        n = int.from_bytes(primary[4:8], 'little')
        kernel = bytearray(primary[:n])
        kernel[0x80c:0x810] = (0xffffffff).to_bytes(4, 'little')
        tree['Q9X64/q9boot'] = seal(kernel) + primary[n:]
        tree['Q9X64/q9boot.old'] = primary
    elif source != 'primary':
        tree['Q9X64/q9boot'] = primary[:-1]
        tree['Q9X64/q9boot.new'] = primary
        if source == 'backup':
            tree['Q9X64/q9boot.old'] = primary
    tree.update({'startup': b'echo wrong-root\r', 'CMDS/q9sh': b'wrong', 'q9boot': b'old'})
    image = fat(tree, work)
    prepare(disk)
    guard = outside(disk)
    with image.open('rb') as src, disk.open('r+b') as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], 'little')*512)
        dst.seek(START*512)
        shutil.copyfileobj(src, dst)
    args = ['qemu-system-x86_64', '-cpu', 'max', '-rtc', 'base=2028-02-29T12:34:00,clock=vm', '-m', '8192', '-usb',
            '-drive', f'file={out}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
            '-device', 'usb-storage,drive=u,bootindex=1', '-nodefaults',
            '-device', 'ich9-ahci,id=sata', '-display', 'none', '-serial', 'stdio',
            '-drive', f'file={disk},if=none,id=d,format=raw', '-device', 'ide-hd,drive=d,bus=sata.0',
            '-nic', 'none' if source=='recovery' else 'user,model=e1000',
            '-audiodev', 'none,id=a', '-device', 'intel-hda',
            '-device', 'hda-duplex,audiodev=a', '-no-reboot']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            boot = exchange(vm)
            expected = {'primary':b'Q9X64/q9boot', 'backup':b'Q9X64/q9boot.old',
                        'invalid-shim':b'Q9X64/q9boot.old', 'recovery':b'embedded x86-64 recovery'}[source]
            lines = [line for line in boot.splitlines() if line and line != b'Q9USB1?']
            if source != 'primary':
                assert lines.pop(0) == b'Q9Boot: '+expected, boot
            assert lines == [b'Q9-OS/x86-64 0.2', b'q9$ '], boot
            assert b'wrong-root' not in boot and b'x86-64 0.2' in boot
            assert b'February 29, 2028 12:34:' in exchange(vm, 'date')
            assert b'Q9-OS/' not in exchange(vm, 'q9sh')
            assert b'Q9-OS/' not in exchange(vm, 'exit')
            for command in ('chd /dd/no-such-directory', 'free /dd/no-such-directory'):
                assert b'Error #000:216' in exchange(vm, command)
            result = exchange(vm, 'free /dd/no-such-directory >>/dd/perr-test')
            assert b'Error #' not in result
            assert b'free: /dd/no-such-directory - Error #000:216' in exchange(vm, 'list /dd/perr-test')
            assert b'/dd' in exchange(vm, 'pwd')
            assert b'MODULES' in exchange(vm, 'dir /dd')
            # Without VGA the 80x24 desktop must fit all five grid columns.
            if source == 'primary':
                assert b'14 x 4' in exchange(vm, 'window /w4 size')
            assert b'netip' in exchange(vm, 'mdir')
            assert b'Total RAM' in exchange(vm, 'mfree -s')
            assert b'Master volume 17%' in exchange(vm, 'volume 17')
            assert b'Master volume 17%' in exchange(vm, 'volume')
            assert b'Master volume 25%' in exchange(vm, 'volume 25')
            # QEMU's analog codec lacks HDMI. A lost selector would request auto.
            reply = exchange(vm, 'play -o hdmi')
            assert b'cannot select output' in reply and b'Error #000:246' in reply, reply
            if source != 'recovery':
                assert b'Gateway reply' in exchange(vm, 'ping')
            assert b'Q9' in exchange(vm, 'echo Q9')
        finally:
            vm.kill()
    assert guard == outside(disk)
    print('PASS native disk', source, flush=True)


if __name__ == '__main__':
    for source in ('primary', 'backup', 'invalid-shim', 'recovery'):
        with tempfile.TemporaryDirectory() as work:
            test(Path(sys.argv[1]).resolve(), Path(work), source)
