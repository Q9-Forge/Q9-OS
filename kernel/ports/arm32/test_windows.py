"""Same command sequence on the QEMU UART and the Zero's physical CDC port."""
import re


def check_windows(command):
    def check(line, marker=b''):
        data = command(line)
        if (marker not in data or b'failed' in data or b'Invalid window' in data
                or b'Unknown command' in data):
            raise RuntimeError((line, marker, data))
        return data

    def free():
        status = check(b'status', b'WinMan /w1 80x24 text')
        return re.search(rb'arena free (\d+) KiB', status).group(1)

    check(b'w80')
    before = free()
    check(b'gplist', b'81920 used, 3 buffers')
    check(b'wgrid')
    check(b'window /w2 size', b'62 x 22')
    check(b'echo left\x0eecho right', b'\r\nright\r\n')
    check(b'\x10-hand', b'\r\nleft-hand\r\n')
    check(b'\x1b[1;5Cstatus', b'WinMan /w2 62x22 text')
    check(b'\x1b[1;5Dstatus', b'WinMan /w1 62x22 text')
    check(b'wscroll')
    check(b'wstack')
    check(b'status', b'WinMan /w3 78x30 text')
    check(b'window /w4 76 1 48 18')
    check(b'status', b'WinMan /w4 46x16 text')
    check(b'\x1b1status', b'WinMan /w1 78x30 text')
    check(b'window /w24 select')
    check(b'window /w24 mosaic')
    check(b'status', b'WinMan /w24 20x10 text')
    check(b'echo last>/w24')
    check(b'window /w1 grid')
    for script in (b'wreset', b'wdefault', b'wprotect', b'whoriz', b'wvert',
                   b'wcolors', b'wover', b'wdraw', b'wcheck', b'wlayer', b'display 1b 23'):
        check(script)
    for script, size in [(b'wplot', b'40x24 graphics'), (b'w40', b'40x24 text'),
                         (b'w128', b'128x48 text'), (b'w80', b'80x24 text')]:
        check(script)
        check(b'status', b'WinMan /w1 ' + size)
    check(b'gplist', b'81920 used, 3 buffers')
    if free() != before:
        raise RuntimeError('window test leaked memory')
    print('PASS window scripts, input isolation, focus, resize, graphics and GP cleanup')
