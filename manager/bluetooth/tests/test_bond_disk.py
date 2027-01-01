"""Verify native Q9 FAT bond-slot I/O across three separate QEMU boots."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

tests = Path(__file__).resolve().parent
repo = tests.parents[2]
sys.path[:0] = [str(repo / p) for p in ('kernel/ports/arm32', 'tools/image', 'packaging')]
from program_builder import ProgramBuilder
from release import fat
from test_hid import boot, expect

build = Path(sys.argv[1]).resolve()
tools = Path(os.environ.get('Q9_TOOLS_ROOT', repo.parent / 'Q9-Tools')).resolve()
rootfs = build / 'rootfs/DD'
files = {path.relative_to(rootfs).as_posix(): path.read_bytes()
         for path in rootfs.rglob('*') if path.is_file()}
prefix = 'ZERO/' if 'ZERO/q9boot' in files else ''
with tempfile.TemporaryDirectory(prefix='q9-bonds-', dir='/tmp') as tmp:
    work = Path(tmp)
    builder = ProgramBuilder(work / 'tools', tools)
    mod = builder.build('btslot', [tests / 'bond_disk_test.c', tests.parent / 'bond_files.c',
                                  tests.parent / 'bonds.c'], native=True, state=4096)
    files[prefix + 'CMDS/btslot'] = mod.read_bytes()
    classic = builder.build('btclassic', [tests / 'classic_test.c', tests.parent / 'classic.c', tests.parent / 'classic_hci.c',
                           tests.parent / 'bonds.c', tests.parent / 'bond_files.c',
                           tests.parent / 'service.c', tests.parent / 'hog_input.c',
                           repo / 'driver/input/hid.c'], native=True,
                           extra=['-DQ9_BT_TEST_NATIVE'], state=4096)
    files[prefix + 'CMDS/btclassic'] = classic.read_bytes()
    usb = repo / 'driver/bluetooth'
    hci = builder.build('bthci', [tests / 'usb_hci_test.c', usb / 'usb_hci.c', usb / 'usb_host.c',
                                  usb / 'usb_register.c', repo / 'driver/usb/host/bus.c',
                                  repo / 'driver/input/hid.c'],
                        native=True, extra=['-DQ9_BT_TEST_NATIVE'], state=4096)
    files[prefix + 'CMDS/bthci'] = hci.read_bytes()
    first_boot = [('bthci', b'Apple HID proxy mode request')]
    if 'Q9_NIMBLE_ROOT' in os.environ:
        nimble = Path(os.environ['Q9_NIMBLE_ROOT']).resolve()
        headers = [arg for directory in ('porting/npl/dummy/include', 'porting/nimble/include',
                   'nimble/include', 'nimble/host/include', 'nimble/transport/include')
                   for arg in ('-isystem', nimble / directory)]
        npl = tests.parent / 'npl'
        options = ['-DQ9_BT_TEST_NATIVE', '-I' + str(npl / 'include'), *headers]
        for name, src, proof in (
            ('btnpl', [tests / 'npl_test.c', npl / 'runtime.c'], b'NimBLE scheduler event queue'),
            ('btpair', [tests / 'nimble_worker_test.c', tests.parent / 'nimble_worker.c',
                        tests.parent / 'service.c', tests.parent / 'hog_input.c',
                        repo / 'driver/input/hid.c', tests.parent / 'nimble_device.c', tests.parent / 'device.c',
                        tests.parent / 'ioman.c', tests.parent / 'hci_path.c', usb / 'usb_hci.c', tests.parent / 'bonds.c'], b'Bluetooth IOMan to NimBLE'),
            ('bthog', [tests / 'nimble_hid_test.c', tests.parent / 'nimble_hid.c',
                       tests.parent / 'nimble_subscribe.c', tests.parent / 'hog_input.c',
                       repo / 'driver/input/hid.c'], b'NimBLE HID discovery'),
        ):
            module = builder.build(name, src, native=True, extra=options, state=4096)
            files[prefix + 'CMDS/' + name] = module.read_bytes()
            first_boot.append((name, proof))
        if os.environ.get('Q9_BT_UPSTREAM_TEST') == '1':
            from nimble_native_sources import FLAGS, includes, sources
            sysroot = Path(subprocess.check_output([builder.cc, '-print-sysroot'], text=True).strip())
            upstream = builder.build('bthost', [*sources(nimble), tests / 'native_libc_test.c'],
                                     native=True, state=65536,
                                     extra=['-DQ9_BT_TEST_NATIVE', '-Wno-error', '-Wno-unused-parameter',
                                            '-include', sysroot / 'include/inttypes.h', *FLAGS, *includes(nimble)])
            files[prefix + 'CMDS/bthost'] = upstream.read_bytes()
            first_boot.append(('bthost', b'upstream NimBLE native worker start'))
    if os.environ.get('Q9_BT_BOOT_WORKER_TEST') == '1':
        worker = builder.build('btserve', [tests / 'boot_worker_test.c'], native=True)
        files[prefix + 'CMDS/btserve'] = worker.read_bytes()
        first_boot.append(('list /dd/SYS/btstarted', b'shared sysgo launched Bluetooth worker'))
    fat(files, work).rename(work / 'sd.img')
    with (work / 'sd.img').open('ab') as disk:
        disk.truncate(4 << 30)
    shutil.copyfile(build / 'kernel.elf', work / 'kernel.elf')
    for commands in ((*first_boot, ('btclassic w', b'Classic mouse paired alongside the keyboard'),
                      ('btslot w', b'stored synthetic bond'),
                      ('btslot u', b'rotated both FAT bond slots')),
                     (('btclassic r', b'Classic mouse and keyboard restored simultaneously'),
                      ('btslot r', b'reloaded synthetic bond'), ('btslot f', b'removed saved bond')),
                     (('btslot c', b'forgotten bond remains absent'),)):
        def check(vm, _):
            expect(vm, b'q9$ ', timeout=45)
            for command, proof in commands:
                vm.stdin.write((command + '\r').encode())
                vm.stdin.flush()
                assert b'PASS ' + proof in expect(vm, b'q9$ ', timeout=20)
        boot(work, check, snapshot=False)
