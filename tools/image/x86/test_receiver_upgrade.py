"""Exercise migration from the old handshake on a disposable Q9 volume."""
from pathlib import Path
import sys
import tempfile

from sync_dd import Link, sync
from test_distribution import boot, check
from test_q9_volume import GUID, outside, prepare
from q9build.module_format import trailer


def test(out, path):
    image = out/'q9-usb.img'
    receiver = (out/'cmds/ddsync').read_bytes()
    # Simulate an older installed receiver without depending on an old build.
    old = receiver.replace(b'Q9SLOTS Q9SYNC1', b'Q9SYNC1' + bytes(8))
    assert old != receiver
    old = old[:-3] + trailer(old[:-3])
    bootfile = (out/'q9boot').read_bytes()
    prepare(path)
    guard = outside(path)
    with boot(path, image) as vm:
        check(vm, 'q9format '+str(GUID), b'FAT32 mounted')
        files = [('CMDS/'+cmd, (out/'cmds'/cmd).read_bytes())
                 for cmd in ('q9sh','ident','pwd')]
        files.extend([('CMDS/ddsync',old), ('startup',b'q9sh <>>>/t0 &\r'),
                      ('SYS/q9ready',b'Q9ROOT1\r')])
        sync(Link(vm.stdout.fileno(),vm.stdin.fileno()), files)
    with boot(path, image) as vm:
        check(vm, 'pwd', b'/h0')
        link = Link(vm.stdout.fileno(),vm.stdin.fileno())
        reports = []
        assert sync(link, [('CMDS/ddsync',receiver),('q9boot',bootfile)],reports.append)==0
        assert any(line.startswith('Upgrading') for line in reports), reports
        check(vm, 'ident -q /h0/q9boot', b' . kernel')
        print('PASS upgraded the legacy receiver before bootfile transfer')
    assert guard == outside(path)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as temp:
        test(Path(sys.argv[1]), Path(temp)/'disk.raw')
