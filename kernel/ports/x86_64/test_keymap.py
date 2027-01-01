#-------------------------------------------------------------------------------------------------
# File:         test_keymap.py
#
# Description:  Boot the native x86-64 disk profile in QEMU and type on the emulated USB keyboard
#               with the built-in US layout, after setkey de and after setkey us.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-29| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
"""Type through setkey layouts on the native x86-64 disk profile.

Q9_X64_DISK=1 sh kernel/ports/x86_64/build.sh /tmp/q9-native
python3 packaging/inventory.py x86-64-disk --stage /tmp/q9-native/rootfs/Q9X64
python3 kernel/ports/x86_64/test_keymap.py /tmp/q9-native
"""
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

OS = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(OS/'packaging'))
sys.path.insert(0, str(OS/'tools'))
sys.path.insert(0, str(OS/'tools/image/x86'))
from release import fat
from test_q9_volume import prepare, START
from test_usb import exchange
from q9_qmp import qmp

out = Path(sys.argv[1]).resolve()
work = Path(tempfile.mkdtemp(prefix='q9-keymap-'))
root = out/'rootfs/Q9X64'
tree = {p.relative_to(root.parent).as_posix(): p.read_bytes() for p in root.rglob('*') if p.is_file()}
image = fat(tree, work)
disk = work/'disk.raw'
prepare(disk)
with image.open('rb') as src, disk.open('r+b') as dst:
    src.seek(int.from_bytes(src.read(512)[454:458], 'little')*512)
    dst.seek(START*512)
    shutil.copyfileobj(src, dst)

args = ['qemu-system-x86_64', '-cpu', 'max', '-m', '2048', '-nodefaults', '-device', 'VGA',
        '-usb', '-drive', f'file={out}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
        '-device', 'usb-storage,drive=u,bootindex=1', '-device', 'qemu-xhci,id=xhci',
        '-device', 'usb-kbd,bus=xhci.0', '-device', 'usb-mouse,bus=xhci.0',
        '-device', 'ich9-ahci,id=sata',
        '-drive', f'file={disk},if=none,id=d,format=raw', '-device', 'ide-hd,drive=d,bus=sata.0',
        '-nic', 'none', '-qmp', f'unix:{work}/qmp,server,nowait', '-display', 'none',
        '-serial', 'stdio', '-no-reboot']
failures = 0


def check(label, data, expected):
    global failures
    good = expected in data
    failures += not good
    print(('ok    ' if good else 'FAIL  ') + label + ('' if good else f': {data!r}'), flush=True)


with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
    try:
        exchange(vm, timeout=60)
        sock = socket.socket(socket.AF_UNIX)
        sock.settimeout(10)
        sock.connect(str(work/'qmp'))
        execute = qmp(sock.makefile('rwb'))

        def keys(*combos):
            """Press each combination (list of QEMU qcodes) on the USB keyboard."""
            for combo in combos:
                execute('send-key', keys=[dict(type='qcode', data=k) for k in combo], **{'hold-time': 60})
                time.sleep(.12)

        def typed(*combos):
            keys(*combos, ['ret'])
            return exchange(vm, timeout=20)

        check('built-in layout is us', exchange(vm, 'setkey'), b'Keyboard layout: us')
        check('US keyboard types y as y', typed(['e'], ['c'], ['h'], ['o'], ['spc'], ['y'], ['z']), b'\nyz\n')
        check('setkey de', exchange(vm, 'setkey DE'), b'Keyboard layout: de')
        # On a German keyboard: Z key (qcode y), Y key (qcode z), Shift-2, AltGr-Q, AltGr-7..0,
        # AltGr-sharp s, AltGr-plus, the ISO key with and without Shift and AltGr,
        # Shift-7, the minus key (qcode slash), the hash key (qcode backslash), sharp s alone.
        reply = typed(['e'], ['c'], ['h'], ['o'], ['spc'], ['y'], ['z'], ['shift', '2'],
                      ['alt_r', 'q'], ['alt_r', '7'], ['alt_r', '8'], ['alt_r', '9'], ['alt_r', '0'],
                      ['alt_r', 'minus'], ['alt_r', 'bracket_right'], ['less'], ['shift', 'less'],
                      ['alt_r', 'less'], ['shift', '7'], ['slash'], ['shift', 'slash'],
                      ['backslash'], ['minus'], ['bracket_left'], ['shift', '0'])
        check('German keys', reply, 'echo zy"@{[]}\\~<>|/-_#ßü=\n'.encode())
        # a, e, o with their umlauts, Backspace over one and Left over another.
        reply = typed(['e'], ['c'], ['h'], ['o'], ['spc'], ['apostrophe'], ['semicolon'], ['bracket_left'],
                      ['shift', 'apostrophe'], ['minus'], ['alt_r', 'e'], ['shift', '3'],
                      ['backspace'], ['left'], ['x'])
        check('Umlauts and line editing', reply.replace(b'\r', b''), '\näöüÄßx€\n'.encode())
        check('current layout de', exchange(vm, 'setkey'), b'Keyboard layout: de')
        check('unknown layout', exchange(vm, 'setkey xx'), b"unknown layout 'xx'")
        check('setkey us', exchange(vm, 'setkey us'), b'Keyboard layout: us')
        check('US layout again', typed(['e'], ['c'], ['h'], ['o'], ['spc'], ['y'], ['shift', '2']), b'\ny@\n')
        check('usage', exchange(vm, 'setkey -?'), b'Usage: setkey [name]')
    finally:
        vm.kill()
        shutil.rmtree(work, ignore_errors=True)
print('PASS setkey us/de on the USB keyboard' if not failures else f'{failures} FAILED')
sys.exit(1 if failures else 0)
