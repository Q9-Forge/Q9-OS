#!/usr/bin/env python3
"""Native RBF manager on a two-partition disk: FAT32 (untouched) and RBF (classic and OS-9000)."""
from pathlib import Path
import os, shutil, struct, subprocess, sys, tempfile
root = Path(__file__).resolve().parents[5]
tool = Path(os.environ.get('RBF_TOOL', root.parent / 'Q9-Tools/DEVELOPMENT/rbf/rbf'))
FIRST, FAT, RBF = 2048, 4096, 32768            # sectors: partition 1 start/size, RBF size


def disk(temp, fmt):
    tree = temp / 'tree'
    (tree / 'sub').mkdir(parents=True, exist_ok=True)
    (tree / 'sub/test.txt').write_bytes(b'Hallo OS9000\n')
    part = temp / f'{fmt}.part'
    part.unlink(missing_ok=True)
    args = ['--format', 'os9000-x86'] if fmt == 'os9000' else ['--format', 'os9-68k', '--sector-size', '512']
    subprocess.run([str(tool), 'create', str(part), '--size', str(RBF * 512), *args, '--tree', str(tree)], check=True,
                   stdout=subprocess.DEVNULL)
    start = FIRST + FAT
    image = bytearray((start + RBF) * 512)
    mbr = bytearray(512)
    struct.pack_into('<4xB3xII', mbr, 446, 0x0c, FIRST, FAT)
    struct.pack_into('<4xB3xII', mbr, 462, 0xda, start, RBF)
    mbr[510:512] = b'\x55\xaa'
    image[:512] = mbr
    image[FIRST * 512:(FIRST + FAT) * 512] = bytes([0xf6]) * (FAT * 512)      # FAT area marker
    image[start * 512:] = part.read_bytes()
    path = temp / f'{fmt}.img'
    path.write_bytes(image)
    return path, start


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='q9-rbffm-') as temp:
        temp = Path(temp); exe = temp / 'test'
        cc = shutil.which('clang') or 'cc'
        env = dict(os.environ)
        if os.uname().sysname == 'Darwin':
            env['SDKROOT'] = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
        subprocess.run([cc, '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                        '-fsanitize=address,undefined', '-I' + str(root / 'include'),
                        '-I' + str(root / 'kernel/paramblock'), '-I' + str(root / 'kernel/native'),
                        str(root / 'kernel/ports/arm64/tests/rbf/manager_test.c'),
                        str(root / 'manager/rbf/rbf_native/rbffm.c'), str(root / 'manager/rbf/common/rbf_format.c'),
                        '-o', str(exe)], check=True, env=env)
        for fmt in ('classic', 'os9000'):
            path, start = disk(temp, fmt)
            before = path.read_bytes()
            subprocess.run([str(exe), str(path), fmt], check=True)
            after = path.read_bytes()
            assert after[:start * 512] == before[:start * 512], 'MBR or FAT partition changed'
            part = temp / f'{fmt}.out'
            part.write_bytes(after[start * 512:])
            subprocess.run([str(tool), 'check', str(part)], check=True)
            out = temp / f'{fmt}-tree'
            subprocess.run([str(tool), 'extract', str(part), str(out)], check=True, stdout=subprocess.DEVNULL)
            data = bytes((i * 7 + 3) & 0xff for i in range(6000)) + b'END'
            assert (out / 'keep.dat').read_bytes() == data
            assert (out / 'small.txt').read_bytes() == b'abcdefghij'
            assert (out / 'sub/test.txt').read_bytes() == b'Hallo OS9000\n'
            assert not (out / 'newdir').exists() and not (out / 'new.dat').exists()
            print(f'{fmt}: host reader agrees')
        path, _ = disk(temp, 'classic')
        subprocess.run([str(exe), str(path), 'fatguard'], check=True)
        print('native RBF manager: all checks passed')
