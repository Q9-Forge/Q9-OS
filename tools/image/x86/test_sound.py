"""Record actual Q9 PCM through an emulated HDA controller on a scratch disk."""
from array import array
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from sync_dd import Link, sync
from test_q9_volume import GUID, machine, prepare
from test_usb import exchange


def build_probe(root, out, work):
    runtime = root / 'lib/q9rt'
    here = root / 'tools/image/x86'
    env = dict(os.environ, CC=os.environ.get('Q9X_CC', 'clang'),
               LD=os.environ.get('Q9X_LD', 'ld.lld'),
               Q9X_MODULE_ENTRY=str(runtime / 'x86/q9rt_x86_entry.S'),
               Q9X_MODULE_LAYOUT=str(runtime / 'x86/q9prog_x86.ld'),
               Q9X_EXTRA_SOURCES=str(runtime / 'q9rt.c'), Q9X_GC_SECTIONS='1')
    subprocess.run(['sh', here / 'build_module.sh', here, 'sound_probe', work,
                    out / 'cmds/q9x86_modfix', '-DQ9X_MOD_NAME="sndprobe"',
                    '-I' + str(runtime), '-I' + str(runtime / 'x86')], env=env, check=True)
    return (work / 'sound_probe').read_bytes()


def record(out, disk, wav, probe):
    options = ['-device', 'intel-hda', '-audiodev',
               f'wav,id=output,path={wav},out.frequency=48000',
               '-device', 'hda-output,audiodev=output']
    with machine(disk, out/'q9-usb.img', *options) as vm:
        try:
            exchange(vm)
            assert b'FAT32 mounted' in exchange(vm, 'q9format '+str(GUID))
            link = Link(vm.stdout.fileno(), vm.stdin.fileno())
            sync(link, [('CMDS/'+name, (out/'dist/CMDS'/name).read_bytes())
                        for name in ('play', 'iniz', 'deiniz', 'volume')] +
                 [('CMDS/sndprobe', probe)])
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
            assert b'cannot select output' in unavailable and (
                b'error 246' in unavailable or b'Error #000:246' in unavailable), unavailable
            probe = '/h0/CMDS/sndprobe'
            missing = exchange(vm, probe+' missing')
            assert b'Missing headphones returned 246' in missing, missing
            assert b'lineout active' in exchange(vm, play+' -l')
            for command in (play+' -o auto', '/h0/CMDS/deiniz snd'):
                reply = exchange(vm, command)
                assert b'play:' not in reply and b'error ' not in reply and b'Error #' not in reply, reply
                assert b'ended with status' not in reply, reply
            mixed = b''.join(exchange(vm, command) for command in (probe+' &', probe, 'wait'))
            assert mixed.count(b'Named line-out playback complete') == 2, mixed
            assert b'ended with status' not in mixed, mixed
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
    assert left == samples[1::2], 'recorded stereo channels differ'
    assert len(left) >= 48000*2, f'only {len(left)} frames recorded'
    # Check consecutive periods within each note. QEMU may insert gaps
    # between periods when the host misses a polling deadline.
    crossings = [i for i in range(1, len(left)) if left[i-1] <= 0 < left[i]]
    pos = 1
    for hz in (392, 494, 587, 784):
        period = 48000 / hz
        consecutive = 0
        for i in range(pos, len(crossings)):
            start, end = crossings[i-1:i+1]
            if abs(end - start - period) <= 3:
                consecutive += 1
            else:
                consecutive = 0
            if consecutive >= 8 and max(left[crossings[i-8]:end]) >= 700:
                pos = i + 1
                break
        else:
            raise AssertionError(f'Missing {hz} Hz tone')
    # A single test signal at 25% never exceeds 750. The two simultaneous opens
    # must mix through the same device after the initial last-close teardown.
    end_of_melody = crossings[pos - 1]
    assert max(map(abs, left[:end_of_melody])) <= 750
    assert max(map(abs, left[end_of_melody:])) > 1000
    print('PASS default playback, absent headphones and concurrent playback through named line out')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(__file__).resolve().parents[3]
        out = Path(sys.argv[1]).resolve()
        tests = root/'driver/sound/hda/tests'
        binary = Path(tmp)/'test_poll'
        subprocess.run(['cc', '-I', tests, '-I', root/'include',
                        '-I', root/'kernel/native',
                        tests/'test_poll.c', '-o', binary], check=True)
        subprocess.run([binary], check=True)
        print('PASS delayed HDA polls, DMA wrap, stalled playback and hardware error')
        disk, wav = Path(tmp)/'disk.raw', Path(tmp)/'sound.wav'
        prepare(disk)
        record(out, disk, wav, build_probe(root, out, Path(tmp) / 'probe'))
        verify(wav.read_bytes())
