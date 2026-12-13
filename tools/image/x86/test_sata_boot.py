"""Prove which kernel actually ran on a disposable GPT disk."""
from pathlib import Path
import sys
import tempfile

from sync_dd import Link, sync
from test_q9_volume import machine, outside, prepare, GUID
from test_usb import exchange

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'kernel/kernel_esp32'))
from seal import crc24


def test(out, path):
    prepare(path)
    guard = outside(path)
    usb = (out/'q9boot').read_bytes()
    length = int.from_bytes(usb[4:8], 'little')
    kernel = usb[:length].replace(b'Q9X: starting', b'HDD: starting')
    assert kernel != usb[:length]
    kernel = kernel[:-3] + crc24(kernel[:-3]).to_bytes(3,'big')
    stream = kernel + usb[length:]
    broken = stream[:-1] + bytes([stream[-1] ^ 1])
    for case, update in [('blank', [('SYS/q9ready', b'Q9ROOT1\r')]),
                         ('missing', [('q9boot', stream)]),
                         ('valid', [('q9boot', broken)]),
                         ('bad CRC', [('q9boot', kernel)]),
                         ('truncated', [])]:
        with machine(path, out/'q9-usb.img') as vm:
            try:
                log = exchange(vm)
                source = b'SATA /q9/q9boot' if case == 'valid' else b'USB recovery stream'
                assert b'Q9Boot: '+source in log, log
                assert (b'HDD: starting' in log) == (case == 'valid'), log
                assert (b'invalid SATA stream' in log) == (case in ('bad CRC','truncated')), log
                if case == 'blank':
                    assert b'FAT32 mounted' in exchange(vm, 'q9format '+str(GUID))
                print('PASS',case,source.decode())
                if update:
                    sync(Link(vm.stdout.fileno(),vm.stdin.fileno()),update)
            finally:
                vm.kill()
        assert guard == outside(path)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]),Path(tmp)/'disk.raw')
