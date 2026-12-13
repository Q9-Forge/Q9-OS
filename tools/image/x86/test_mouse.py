"""Boot the PC image under QEMU, exercise the shared HID and WINMAN paths."""
import json
from pathlib import Path
import socket
import sys
import tempfile
import time

from sync_dd import Link, sync
from test_q9_volume import GUID, machine, prepare
from test_usb import exchange


def exercise(vm, work):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(work/'qmp'))
        with sock.makefile('rwb') as stream:
            assert "QMP" in json.loads(stream.readline())

            def execute(name, **arguments):
                stream.write(json.dumps(dict(execute=name, arguments=arguments)).encode()+b'\n')
                stream.flush()
                while True:
                    reply = json.loads(stream.readline())
                    if 'event' not in reply:
                        assert 'return' in reply, reply
                        return reply['return']

            def window(args, expected=b''):
                reply = exchange(vm, '/h0/CMDS/window '+args)
                assert expected in reply and b'error ' not in reply, reply

            def move(dx, dy, expected):
                execute('human-monitor-command', **{'command-line': f'mouse_move {dx} {dy}'})
                time.sleep(.15)
                window('/w1 mouse', expected)

            def button(down):
                execute('input-send-event', events=[
                    {'type':'btn', 'data':{'button':'left', 'down':down}}])
                time.sleep(.15)
                window('/w1 mouse', b'buttons 1' if down else b'buttons 0')

            def frame():
                execute('screendump', filename=str(work/'display.ppm'))
                return (work/'display.ppm').read_bytes().split(b'\n', 3)[3]

            execute('qmp_capabilities')
            window('/w1 mouse', b'Mouse 480,384')
            before = frame()
            move(20, 30, b'Mouse 500,414')
            after = frame()
            # Grid centered on 1024x768. Check the actual sprite, away from text.
            start = (384*1024+512)*3
            assert before[start:start+24*3072] != after[start:start+24*3072]
            # Both spellings must refer to one hold, released by one deiniz.
            for name in ('w2', '/w2'):
                reply = exchange(vm, '/h0/CMDS/iniz -k '+name)
                assert b'error' not in reply and b'ended with status' not in reply, reply
            window('/w1 grid')
            window('/w2 40 16 32 16')
            window('/w2 select')
            window('/w2 size', b'30 x 14')
            move(72, 90, b'Mouse 572,504')
            button(True)
            move(32, 32, b'Mouse 604,536 buttons 1')
            button(False)
            window('/w2 size', b'34 x 16')
            execute('device_del', id='mouse')
            time.sleep(.5)
            window('/w1 mouse', b'No mouse connected')
            execute('device_add', driver='usb-mouse', bus='xhci.0', id='replacement')
            time.sleep(.5)
            window('/w1 mouse', b'Mouse 512,384')
            # Drag the middle of the title bar down two rows. Its old
            # location must become background and the size must be preserved.
            move(-96, -120, b'Mouse 416,264 buttons 0 wheel 0 /w2')
            button(True)
            move(32, 32, b'Mouse 448,296 buttons 1')
            button(False)
            window('/w2 size', b'34 x 16')
            move(-32, -32, b'Mouse 416,264 buttons 0 wheel 0')
            reply = exchange(vm, '/h0/CMDS/window /w1 mouse')
            assert b'/w2' not in reply, reply
            # A game owns its window through its input path. Closing with
            # the mouse must stop the writer and release its last path.
            reply = exchange(vm, '/h0/CMDS/agi /h0/GAMES/bayou.agi <>>>/w2 &')
            assert b'+' in reply, reply
            time.sleep(1)
            assert b' agi' in exchange(vm, 'procs')
            reply = exchange(vm, '/h0/CMDS/deiniz w2')
            assert b'error' not in reply and b'ended with status' not in reply, reply
            reply = exchange(vm, '/h0/CMDS/deiniz /w2')
            assert b"can't access" in reply, reply
            move(104, 32, b'Mouse 520,296')
            move(100, 0, b'Mouse 620,296 buttons 0 wheel 0 /w2')
            button(True)
            button(False)
            for _ in range(10):
                reply = exchange(vm, 'procs')
                if b' agi' not in reply: break
                time.sleep(.1)
            assert b' agi' not in reply, reply
            move(-16, 0, b'Mouse 604,296')
            reply = exchange(vm, '/h0/CMDS/window /w1 mouse')
            assert b'/w2' not in reply, reply
            print('PASS title-bar close terminates AGI and mouse still moves')
            print('PASS xHCI mouse, cursor pixels, buttons, drag, resize, removal and reconnect')


def main(out):
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        disk = work/'test.raw'
        prepare(disk)
        with machine(disk, out/'q9-usb.img', '-device', 'usb-mouse,bus=xhci.0,id=mouse',
                     '-qmp', f'unix:{work}/qmp,server=on,wait=off', xhci=True) as vm:
            try:
                assert b'xHCI' in exchange(vm)
                assert b'FAT32 mounted' in exchange(vm, 'q9format '+str(GUID))
                link = Link(vm.stdout.fileno(), vm.stdin.fileno())
                sync(link, [(n, (out/'dist'/n).read_bytes()) for n in
                            ('CMDS/window', 'CMDS/iniz', 'CMDS/deiniz', 'CMDS/agi', 'GAMES/bayou.agi')])
                exercise(vm, work)
            finally:
                vm.kill()


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve())
