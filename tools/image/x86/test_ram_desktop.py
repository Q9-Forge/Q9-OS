"""Measure and boot a compact desktop on an isolated, diskless QEMU PC.

The current loader may select a SATA installation. Keep this test image
temporary until a separate live boot policy is implemented and tested.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from pack_usb import pack
from sync_dd import tree
from common.rbf_image import RbfImage
from test_distribution import check
from test_usb import exchange

root = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(Path(os.getenv('Q9_GAMES_ROOT', root.parent/'Q9-Games')).resolve()))
from game_package import FREE_AGI, DEFAULT
from game_scripts import allgames, gamestack, menu


def build(source, work):
    for name in ('q9boot', 'q9boot.elf', 'cfg/rbram', 'rbata/rbata'):
        (work/name).parent.mkdir(exist_ok=True)
        shutil.copyfile(source/name, work/name)
    wanted = {'GAMES/'+n+'.agi' for n in FREE_AGI} | {'GAMES/'+n+'.z3' for n in DEFAULT}
    files = {name: data for name, data in tree(source/'dist')
             if name != 'SYS/q9ready' and (not name.startswith('GAMES/') or name in wanted)}
    assert wanted <= files.keys()
    games = [(name, files[name]) for name in sorted(wanted)]
    commands = [Path(name).name for name in files if name.startswith('CMDS/')]
    files['SCRIPTS/allgames'] = allgames(games)
    files['SCRIPTS/gamestack'] = gamestack(len(games))
    files['SCRIPTS/games'] = menu(commands, games)
    files['SYS/motd'] = b'Q9 live desktop   /dd RAM disk   Changes disappear on reboot.\r'
    files['startup'] = b'list /dd/SYS/motd\r' + files['startup']
    disk = RbfImage(4096, 'Q9LIVE')
    dirs = {Path('.'): disk.root_fd}
    for name, data in sorted(files.items()):
        path = Path(name)
        for parent in reversed(path.parents):
            if parent not in dirs:
                dirs[parent] = disk.mkdir(dirs[parent.parent], parent.name)
        disk.add_file(dirs[path.parent], path.name, data)
    disk.save(str(work/'disk.img'))
    print(len(files), 'files, next free sector', disk.next_lsn, 'of 4096')
    pack(work)


def test(image):
    args = ['qemu-system-i386', '-machine', 'pc', '-m', '64', '-usb',
            '-drive', f'if=none,id=stick,format=raw,readonly=on,file={image}',
            '-device', 'usb-storage,drive=stick,bootindex=1',
            '-display', 'none', '-monitor', 'none', '-serial', 'stdio']
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            check(vm, '', b'q9$ ')
            check(vm, 'pwd', b'/r0')
            check(vm, 'games', b'kalah')
            for control, status in [(b'\x03',3), (b'\x05',2)]:
                vm.stdin.write(b'bad'+control)
                vm.stdin.flush()
                assert b'bad' in exchange(vm)
                vm.stdin.write(b'kalah\rpartial'+control)
                vm.stdin.flush()
                result = exchange(vm)
                print("Testing keyboard signal", status)
                assert b'PIGEON PLAGUE' in result and b'status '+str(status).encode() in result, result
                assert b'kalah' not in check(vm,'procs')
            check(vm,'tmode intr=0 quit=0')
            check(vm,'tmode',b'intr=0x00 quit=0x00')
            check(vm,'tmode intr=3 quit=5')
            check(vm, 'wgrid')
            check(vm, 'window /w2 size', b'62 x 22')
            check(vm, 'mdir', b'winman')
            check(vm, 'mfree', b'free')
            check(vm, 'agi --smoke bayou', b'AGI frames=130')
            check(vm, 'zmachine --demo beacon', b'Beacon restored')
            check(vm, 'kalah\rk\r2\r1\r1\r-1\r-1\rq', b'My Move')
        finally:
            vm.kill()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        build(Path(sys.argv[1]), Path(tmp))
        test(Path(tmp)/'q9-usb.img')
