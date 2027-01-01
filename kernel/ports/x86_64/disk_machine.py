"""Start QEMU with a private copy of the FAT32 desktop disk."""
from pathlib import Path
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(root/part) for part in ('packaging', 'tools', 'tools/image/x86')]
from release import fat
from test_q9_volume import prepare, START


def start(out, work, extra, nic, *options):
    """Boot the built tree with extra files in /dd. The caller ends the process."""
    disk = work/'disk.raw'
    tree_root = out/'rootfs/Q9X64'
    tree = {p.relative_to(tree_root.parent).as_posix(): p.read_bytes()
            for p in tree_root.rglob('*') if p.is_file()}
    tree.update({'Q9X64/'+name: data for name, data in extra.items()})
    image = fat(tree, work)
    prepare(disk)
    with image.open('rb') as src, disk.open('r+b') as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], 'little')*512)
        dst.seek(START*512)
        shutil.copyfileobj(src, dst)
    return subprocess.Popen(
        ['qemu-system-x86_64', '-cpu', 'max', '-m', '8192', '-usb', '-nodefaults',
         '-drive', f'file={out}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
         '-device', 'usb-storage,drive=u,bootindex=1', '-device', 'ich9-ahci,id=sata',
         '-display', 'none', '-serial', 'stdio',
         '-drive', f'file={disk},if=none,id=d,format=raw', '-device', 'ide-hd,drive=d,bus=sata.0',
         '-nic', nic, *options, '-no-reboot'],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE)
