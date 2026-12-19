"""Exercise a staged distribution on a disposable SATA image under QEMU."""
from contextlib import contextmanager
from pathlib import Path
import os
import sys
import tempfile

from sync_dd import Link, sync, tree
from test_q9_volume import GUID, machine, outside, prepare
from test_usb import exchange


@contextmanager
def boot(path, image):
    with machine(path, image) as vm:
        try:
            exchange(vm)
            yield vm
        finally:
            vm.kill()


def check(vm, command, expected=b'q9$ '):
    result = exchange(vm, command)
    assert expected in result and b'error ' not in result and b'Error #' not in result and b'ended with status' not in result, result
    print('PASS', command)
    return result


def test(out, path):
    image = out/'q9-usb.img'
    games = {'GAMES/bayou.agi', 'GAMES/beacon.z3', 'GAMES/dept.agi', 'GAMES/raakatu.z3'}
    files = [(name,data) for name,data in tree(out/'dist')
             if not name.startswith('GAMES/') or name in games]
    staged = dict(files)
    assert games <= staged.keys()
    assert 'SCRIPTS/wwild' in staged and 'SYS/gamewins' not in staged
    root = Path(__file__).resolve().parents[3]
    sys.path.insert(0, str(Path(os.getenv('Q9_GAMES_ROOT', root.parent/'Q9-Games')).resolve()))
    from game_scripts import allgames
    # Validate the full launcher, then run only the games in the test image.
    collection = [('GAMES/'+p.name, None) for p in sorted((out/'dist/GAMES').iterdir())
                  if p.suffix in ('.agi', '.z3')]
    assert staged['SCRIPTS/allgames'] == allgames(collection)
    demo = allgames(files)
    files = [(name, demo if name == 'SCRIPTS/allgames' else data) for name, data in files]
    from wildbits import themes
    expected = dict(themes())
    assert 'SCRIPTS/countchocula' in expected
    for name, data in expected.items():
        assert staged[name] == data, name
    assert files[-1] == ('SYS/q9ready', b'Q9ROOT1\r')
    for name, data in files:
        if name == 'startup' or name.startswith('SCRIPTS/'):
            assert b'\n' not in data and data.endswith(b'\r'), name
    prepare(path)
    guard = outside(path)
    with boot(path,image) as vm:
        check(vm,'pwd',b'/r0')
        check(vm,'alias',b'/dd  /r0')
        check(vm,'alias /app /dd/CMDS')
        check(vm,'alias /more /app')
        check(vm,'dir /MORE',b'mdir')
        assert b'215' in exchange(vm,'alias /app /more')
        check(vm,'dir /more',b'mdir')
        check(vm,'alias -d more')
        assert b'/more ' not in check(vm,'alias',b'/app  /dd/CMDS')
        check(vm,'alias -d app')
        check(vm,'q9format '+str(GUID),b'FAT32 mounted')
        link = Link(vm.stdout.fileno(),vm.stdin.fileno())
        before = check(vm,'tmode',b'intr=0x03 quit=0x05')
        sync(link,files[:-1]+[('SYS/q9ready',b'Q9')])
        assert check(vm,'tmode') == before
    with boot(path,image) as vm:
        check(vm,'pwd',b'/r0')
        check(vm,'dir /h0',b'GAMES')
        link = Link(vm.stdout.fileno(),vm.stdin.fileno())
        assert sync(link,files[-1:]) == 8
    with boot(path,image) as vm:
        check(vm,'pwd',b'/h0')
        check(vm,'dir /dd',b'SCRIPTS')
        check(vm,'dir /r0',b'q9boot')
        check(vm,'chd games')
        check(vm,'pwd',b'/h0/games')
        check(vm,'chd /dd')
        check(vm,'window /w1 size',b'80 x 24')
        check(vm,'gplist',b'Font')
        # Execute by bare name over COM1 and verify the actual display bytes.
        for name, data in expected.items():
            encoded = bytes(int(field, 16) for field in data.split()[1:])
            check(vm, Path(name).name, encoded.replace(b'\r', b'\n'))
        assert b'kalah' in check(vm,'games',b'bayou')
        for choice in ('k','p'):
            check(vm, 'kalah\r'+choice+'\r2\r1\r1\r-1\r-1\rq', b'My Move')
        check(vm,'wwild')
        assert b'221' in exchange(vm,'echo missing >/w8')
        check(vm,'iniz w2 w3 w4 w5 w6 w7')
        check(vm,'iniz w')
        check(vm,'deiniz w8')
        check(vm,'echo resident >/w8')
        for unit in range(8, 25):
            check(vm,'iniz w')
        assert b'221' in exchange(vm,'echo exhausted >/w')
        check(vm,'deiniz w12')
        check(vm,'iniz w')
        check(vm,'ident -m w12',b'Good CRC')
        for unit in range(2, 25):
            check(vm,f'deiniz w{unit}')
        for script in ('wcheck', 'wdefault', 'wdev', 'wlayer', 'wprotect', 'wreset'):
            check(vm,script)
        check(vm,'wgrid')
        check(vm,'window /w2 size',b'62 x 22')
        check(vm,'wstack')
        check(vm,'window /w2 size',b'78 x 30')
        check(vm,'deiniz w2 w3 w4')
        check(vm,'window /w2 size',b'74 x 26')
        check(vm,'wdraw')
        check(vm,'agi --smoke bayou',b'AGI frames=130')
        check(vm,'agi --smoke dept',b'AGI frames=130')
        check(vm,'zmachine --demo beacon',b'Beacon restored in 4 moves.')
        check(vm,'zmachine --demo raakatu',b'Coin taken.')
        check(vm,'echo PERSISTENT >/dd/proof')
        link = Link(vm.stdout.fileno(),vm.stdin.fileno())
        assert sync(link, files) == 0
    with boot(path,image) as vm:
        check(vm,'list /dd/proof',b'PERSISTENT')
        check(vm,'allgames')
        check(vm,'window /w6 size',b'23 x 10')
        running = check(vm,'procs')
        assert running.count(b'agi') >= 2 and running.count(b'zmachine') >= 2, running
    assert guard == outside(path)
    print('PASS persistent root, recovery, changed files, windows, games and partition guards')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]), Path(tmp)/'disk.raw')
