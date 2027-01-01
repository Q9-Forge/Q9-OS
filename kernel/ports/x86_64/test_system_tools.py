"""Run the process, volume and file attribute commands on the FAT32 desktop disk."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disk_machine import start
from test_usb import exchange

CLOCK = '2028-02-29T12:34:00'

out = Path(sys.argv[1]).resolve()
show = '-v' in sys.argv
with tempfile.TemporaryDirectory() as folder, \
        start(out, Path(folder), {}, 'none', '-rtc', f'base={CLOCK},clock=vm') as vm:
    try:
        exchange(vm)

        def expect(command, *patterns):
            reply = exchange(vm, command)
            if show:
                print(reply.decode('latin1'))
            for pattern in patterns:
                assert re.search(pattern, reply, re.M), (command, pattern, reply)
            print('PASS', command, flush=True)
            return reply

        expect('ps', rb'PID TTY +TIME CMD', rb'^ +\d+ \w+ +\d\d:\d\d:\d\d q9sh', rb' ps$')
        expect('ps -ef', rb'^UID', rb'12:3\d \w+ +\d\d:\d\d:\d\d ps$', rb' sysgo$')
        expect('ps aux', rb'^USER', rb' q9sh$')
        expect('ps -l', rb'^S +UID')
        expect('ps -p 9999')
        expect('who -H', rb'^NAME', rb'2028-02-29 12:3\d')
        expect('who am i', rb'2028-02-29')
        expect('who -q', rb'# users=\d')
        expect('df', rb'^/dd +\d+ +\d+ +\d+ +\d+% /dd')
        expect('df -hT /dd/CMDS', rb'^/dd +fatfm +[\d.]+[KMG]')
        expect('df /nothing', rb"cannot access '/nothing' - Error #000:\d+")
        expect('touch /dd/new')
        expect('ls -l /dd/new', rb'Feb 29 12:3\d')
        expect('touch -c /dd/absent')
        assert b'absent' not in exchange(vm, 'dir /dd')
        expect('touch /dd/SYS')
        # FAT keeps one flag: read-only once nobody may write.
        expect('attr /dd/new', rb'/dd/new +--ewrewr')
        expect('attr /dd/new -nw', rb'/dd/new +--ewrewr')
        expect('attr /dd/new -nwnpw', rb'/dd/new +--e-re-r')
        expect('del /dd/new', rb'unable to delete')
        expect('attr /dd/new -w', rb'/dd/new +--ewrewr')
        assert b'Error' not in exchange(vm, 'del /dd/new')
        expect('hostname', rb'^q9$')
        expect('hostname pi400')
        expect('hostname', rb'^pi400$')
        expect('hostname bad_name', rb'letters, digits')
        expect('list /dd/ETC/hostname', rb'^pi400$')
        # The directory names the parent, the file keeps its contents.
        expect('rename /dd/ETC/hostname former')
        expect('hostname', rb'^q9$')
        expect('list /dd/ETC/former', rb'^pi400$')
        expect('rename /dd/ETC/absent other', rb'unable to rename')
        expect('mv /dd/ETC/former /dd/SYS/hostname')
        expect('hostname', rb'^pi400$')
        expect('setenv COLOR blue')
        expect('printenv', rb'^COLOR=blue$')
        expect('/dd/CMDS/printenv', rb'^COLOR=blue$')
        expect('/dd/CMDS/printenv COLOR', rb'^blue$')
        assert b'blue' not in expect('/dd/CMDS/printenv COL')
        expect('whereis ps kernel', rb'^ps: /dd/CMDS/ps', rb'^kernel: kernel \(module\)')
    finally:
        vm.kill()
