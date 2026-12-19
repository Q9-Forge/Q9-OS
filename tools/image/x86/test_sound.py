"""Record actual Q9 PCM through an emulated HDA controller on a scratch disk."""
from array import array
from pathlib import Path
import subprocess
import sys
import tempfile

from sync_dd import Link, sync
from test_q9_volume import GUID, machine, prepare
from test_usb import exchange


def record(out, disk, wav):
    options = ['-device', 'intel-hda', '-audiodev',
               f'wav,id=output,path={wav},out.frequency=48000',
               '-device', 'hda-output,audiodev=output']
    with machine(disk, out/'q9-usb.img', *options) as vm:
        try:
            exchange(vm)
            assert b'FAT32 mounted' in exchange(vm, 'q9format '+str(GUID))
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            sync(link, [('CMDS/'+name, (out/'dist/CMDS'/name).read_bytes())
                        for name in ('play', 'iniz', 'deiniz', 'volume')])
            volume = '/h0/CMDS/volume'
            def check_volume(arg, level):
                reply = exchange(vm, volume+arg)
                assert f'Master volume {level}%'.encode() in reply, reply
            check_volume('', 25)
            check_volume(' 0', 0)
            check_volume('', 0)
            for invalid in (' 101', ' -1', ' 25x', ' 1 2'):
                assert b'Usage:' in exchange(vm, volume+invalid)
            check_volume('', 0)
            check_volume(' 25', 25)
            play = '/h0/CMDS/play'
            assert b'ended with status' not in exchange(vm, '/h0/CMDS/iniz -k snd')
            listing = exchange(vm, play+' -l')
            assert b'lineout active' in listing and b'hdmi' not in listing, listing
            unavailable = exchange(vm, play+' -o hdmi')
            assert b'cannot select output (error 246)' in unavailable, unavailable
            assert b'lineout active' in exchange(vm, play+' -l')
            for command in (play+' -o auto', '/h0/CMDS/deiniz snd', play+' &',
                            play+' -o lineout', 'procs'):
                reply = exchange(vm, command)
                assert b'play:' not in reply and b'error ' not in reply and b'Error #' not in reply, reply
                assert b'ended with status' not in reply, reply
        finally:
            vm.terminate()


def verify(data):
    # QEMU can leave RIFF and data lengths at zero on termination.
    assert data[:4] == b'RIFF' and data[8:16] == b'WAVEfmt '
    assert data[20:28] == bytes.fromhex('0100020080bb0000')
    assert data[34:40] == b'\x10\0data'
    samples = array('h', data[44:])
    if sys.byteorder == 'big':
        samples.byteswap()
    left = samples[::2]
    assert left == samples[1::2] and len(left) >= 48000*3
    # First call plays four 400 ms notes. Allow for backend startup latency.
    pos = 0
    for hz in (392, 494, 587, 784):
        for start in range(pos, min(pos+28800, len(left)-4800), 480):
            block = left[start:start+4800]
            crossings = sum(a <= 0 < b for a, b in zip(block, block[1:]))
            if abs(crossings*10-hz) <= 12 and max(block) >= 725:
                pos = start+4800
                break
        else:
            raise AssertionError(f'Missing {hz} Hz tone')
    # A single test signal at 25% never exceeds 750. The two simultaneous opens
    # must mix through the same device after the initial last-close teardown.
    assert max(map(abs, left[:60000])) <= 750
    assert max(map(abs, left[80000:])) > 1000
    print('PASS master volume, persistence, HDA stereo, four pitches, detach, reopen and concurrent mixing')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(__file__).resolve().parents[3]
        tests = root/'driver/sound/hda/tests'
        binary = Path(tmp)/'test_poll'
        subprocess.run(['cc', '-I', tests, '-I', root/'include',
                        '-I', root/'kernel/native',
                        tests/'test_poll.c', '-o', binary], check=True)
        subprocess.run([binary], check=True)
        print('PASS delayed HDA polls, DMA wrap, stalled playback and hardware error')
        disk, wav = Path(tmp)/'disk.raw', Path(tmp)/'sound.wav'
        prepare(disk)
        record(Path(sys.argv[1]), disk, wav)
        verify(wav.read_bytes())
