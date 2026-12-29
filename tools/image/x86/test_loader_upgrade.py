"""Exercise a loader upgrade while a previous system rollback remains open."""

from pathlib import Path
import sys
import tempfile

from test_installer import boot, command, guest, installer_prompt
from test_q9_volume import GUID, outside, prepare


def test(system, loader, disk):
    prepare(disk)
    blank = outside(disk)
    suffix = ' ' + str(GUID)
    with guest(disk, system) as vm:
        installer_prompt(vm)
        command(vm, 'q9format' + suffix, b'FAT32 mounted')
        command(vm, 'install fresh' + suffix, b'Installation verified.')
        command(vm, 'install status', b'Rollback record present.')
    original = outside(disk)
    with guest(disk, loader) as vm:
        installer_prompt(vm)
        setup = command(vm, 'install status', b'Prior system rollback record retained.')
        assert b'Rollback record present.' not in setup
        command(vm, 'install upgrade' + suffix, b'Installation verified.')
        command(vm, 'install verify' + suffix, b'Installation verified.')
        listing = command(vm, 'dir /h0', b'q9hdundo.bin')
        assert b'q9undo.bin' in listing and b'q964bios.sys' in listing
    updated = outside(disk)
    assert updated[0][:440] != original[0][:440]
    assert updated[0][440:] == blank[0][440:] and updated[1] == blank[1]
    with guest(disk) as vm:
        assert b'Q9-OS/x86-64' in boot(vm)
        command(vm, 'mdir', b'winman')
    with guest(disk, loader) as vm:
        installer_prompt(vm)
        command(vm, 'install rollback' + suffix, b'Rollback verified.')
        listing = command(vm, 'dir /h0', b'q9undo.bin')
        assert b'q9hdundo.bin' not in listing
    assert outside(disk) == original
    with guest(disk, system) as vm:
        installer_prompt(vm)
        command(vm, 'install verify' + suffix, b'Installation verified.')
        command(vm, 'install rollback' + suffix, b'Rollback verified.')
    assert outside(disk) == blank
    print('PASS independent loader upgrade, disk boot, and both rollback records', flush=True)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        test(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(folder) / 'virtual.raw')
