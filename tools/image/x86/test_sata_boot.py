"""Prove which kernel actually ran on a disposable GPT disk."""
from pathlib import Path
import sys
import tempfile

from boot_check import check_boot, local_modules
from sync_dd import Link, sync
from test_q9_volume import machine, outside, prepare, GUID
from test_usb import exchange

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.module_format import seal


def test(out, path):
    prepare(path)
    guard = outside(path)
    usb = (out/'q9boot').read_bytes()
    length = int.from_bytes(usb[4:8], 'little')
    # Identify the running kernel through its module header, even on a quiet boot.
    changed = bytearray(usb[:length])
    changed[22:24] = (291).to_bytes(2, 'little')
    kernel = bytes(seal(changed))
    stream = kernel + usb[length:]
    broken = stream[:-1] + bytes([stream[-1] ^ 1])
    def fault(vm, command):
        result = exchange(vm, command)
        assert b'error ' not in result and b'Error #' not in result and b'ended with status' not in result, result

    # Only inject faults on the disposable guest disk. The receiver refuses
    # invalid bootfiles, so put bad bytes in ordinary files before copying.
    recovery = b'USB recovery stream'
    primary = b'SATA /h0/q9boot'
    backup = primary+b'.old'
    for case, source, marked in [
            ('blank', recovery, False), ('missing', recovery, False),
            ('valid', primary, True), ('rotated', primary, False),
            ('bad CRC', backup, True), ('repaired', primary, False),
            ('rename gap', backup, True), ('truncated', backup, True),
            ('both invalid', recovery, False)]:
        with machine(path, out/'q9-usb.img') as vm:
            try:
                log = exchange(vm)
                assert b'Q9Boot: '+source in log.splitlines(), log
                header = exchange(vm, 'ident -m kernel')
                assert b'Edition:' in header and (b'#291' in header) == marked, header
                assert (b'invalid SATA stream' in log) == (case in ('bad CRC','truncated','both invalid')), log
                if case == 'blank':
                    assert b'FAT32 mounted' in exchange(vm, 'q9format '+str(GUID))
                print('PASS',case,source.decode())
                link = Link(vm.stdout.fileno(),vm.stdin.fileno())
                if case == 'missing':
                    assert check_boot(link, stream) == len(local_modules(usb))
                    for bad in (kernel, broken):
                        try:
                            check_boot(link, bad)
                        except ValueError as error:
                            assert ('module 2 differs' if bad == kernel else 'Invalid q9boot') in str(error), error
                        else:
                            raise AssertionError('Accepted invalid SATA candidate')
                    print('PASS preflight accepts revised kernel and rejects missing modules and bad CRC')
                    sync(link,[('q9boot',stream)])
                elif case == 'blank':
                    sync(link,[('SYS/q9ready',b'Q9ROOT1\r')])
                elif case == 'valid':
                    assert check_boot(link) == len(local_modules(usb))
                    sync(link,[('q9boot',usb), ('bad',broken), ('short',kernel)])
                elif case == 'rotated':
                    assert sync(link,[('q9boot',usb)]) == 0
                    fault(vm,'del /h0/q9boot')
                    fault(vm,'copy /h0/bad /h0/q9boot')
                elif case == 'bad CRC':
                    sync(link,[('q9boot',usb)])
                elif case == 'repaired':
                    fault(vm,'del /h0/q9boot')
                    fault(vm,'copy /r0/q9boot /h0/q9boot.new')
                elif case == 'rename gap':
                    fault(vm,'copy /h0/short /h0/q9boot')
                elif case == 'truncated':
                    fault(vm,'del /h0/q9boot.old')
                    fault(vm,'copy /h0/bad /h0/q9boot.old')
            finally:
                vm.kill()
        assert guard == outside(path)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]),Path(tmp)/'disk.raw')
