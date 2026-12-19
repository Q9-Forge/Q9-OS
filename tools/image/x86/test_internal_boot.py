"""Install to a disposable GPT image, then boot it with no USB storage."""
import subprocess
import sys
import tempfile
from pathlib import Path
from internal_boot import build, plan
from test_q9_volume import GUID, prepare, outside, machine
from test_usb import exchange
from sync_dd import Link, sync


def test(out, disk):
    prepare(disk)
    image = out/'q9-usb.img'
    code, files = build(image.read_bytes())
    before = outside(disk)
    with machine(disk,image) as vm:
        try:
            exchange(vm)
            assert b'FAT32 mounted' in exchange(vm,'q9format '+str(GUID))
            sync(Link(vm.stdout.fileno(),vm.stdin.fileno()), [
                *files.items(), ('q9boot',(out/'q9boot').read_bytes()), ('SYS/q9ready',b'Q9ROOT1\r')])
        finally:
            vm.kill()
    with disk.open('r+b') as f:
        def read(start,n):
            f.seek(start*512)
            return f.read(n*512)
        args = (read,disk.stat().st_size//512,GUID,code,files)
        old, new = plan(*args)
        assert old[440:]==new[440:]
        try:
            plan(*args,digest=lambda *_: bytes(32))
        except ValueError as error:
            assert 'Disk bytes differ' in str(error)
        else:
            raise AssertionError('Accepted changed files')
        f.seek(0)
        f.write(new)
    print('Verified GPT, FAT and payload, starting without USB')
    with subprocess.Popen(['qemu-system-i386','-machine','pc','-m','128',
        '-device','ich9-ahci,id=sata','-display','none','-monitor','none','-serial','stdio',
        '-drive',f'file={disk},if=none,format=raw,id=d','-device','ide-hd,drive=d,bus=sata.0,bootindex=1'],
        stdin=subprocess.PIPE,stdout=subprocess.PIPE) as vm:
        try:
            log = exchange(vm)
            assert b'Q9BIOS: internal disk' not in log and b'Q9Boot: SATA /h0/q9boot' in log,log
            assert b'files match' in exchange(vm,'cmp /r0/q9boot /h0/q9boot')
            assert b'q9sh' in exchange(vm,'ver')
        finally:
            vm.kill()
    left,right = outside(disk)
    assert left[440:]==before[0][440:] and right==before[1]
    print('PASS internal BIOS boot, SATA stream, recovery disk and partition guards')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]),Path(tmp)/'disk.raw')
