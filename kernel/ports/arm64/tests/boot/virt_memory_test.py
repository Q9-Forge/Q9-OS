#!/usr/bin/env python3
"""QEMU virt RAM discovery from the device tree.

1. Host: the loader's environment.c and the shared FDT parser normalize real
   QEMU device trees (dumped for several -m sizes, plus reservations and a
   missing tree) with and without Q9A_MMU=identity.
2. QEMU: identity-MMU and MMU-off images boot with several -m sizes; mfree
   must grow exactly with the configured RAM.
"""
import os
import re
import selectors
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

arm = Path(__file__).resolve().parents[2]
repository = arm.parents[2]
workspace = repository.parent
qemu = Path(os.environ.get('Q9A_DHF_QEMU', workspace / 'Q9-Flux/Q9-Flux-PI400/build/qemu-system-aarch64'))
if not qemu.is_file():
    raise SystemExit('Build QEMU with the Q9 DHF overlay or set Q9A_DHF_QEMU')
MiB = 1 << 20
RAM_BASE = 0x40000000
RESERVED_END = RAM_BASE + 16 * MiB
FALLBACK_END = 0x48000000
USABLE_LIMIT = 1 << 32
BLOCK = 2 * MiB


def dump_tree(path, size):
    subprocess.run([str(qemu), '-machine', f'virt,gic-version=2,dumpdtb={path}', '-cpu', 'cortex-a72',
                    '-m', size, '-display', 'none'], check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)


def host_ranges(harness, tree):
    output = subprocess.run([str(harness), str(tree)], check=True, capture_output=True, text=True).stdout
    lines = output.split('\n')
    context = lines[0] == 'context 1'
    return context, [tuple(int(v, 16) for v in line.split()) for line in lines[1:] if line]


def host_tests(temp):
    cc = shutil.which('clang') or 'cc'
    env = dict(os.environ)
    if sys.platform == 'darwin':
        env['SDKROOT'] = subprocess.check_output(['xcrun', '--show-sdk-path'], text=True).strip()
    trees = {}
    for size in ('64M', '128M', '129M', '256M', '5G'):
        trees[size] = temp / f'virt-{size}.dtb'
        dump_tree(trees[size], size)
    dtc = shutil.which('dtc')
    if dtc:
        # A firmware reservation inside usable RAM must split the range.
        source = subprocess.check_output([dtc, '-q', '-I', 'dtb', '-O', 'dts', str(trees['256M'])], text=True)
        source = source.replace('/dts-v1/;', '/dts-v1/;\n/memreserve/ 0x42000000 0x100000;', 1)
        trees['reserved'] = temp / 'virt-reserved.dtb'
        subprocess.run([dtc, '-q', '-I', 'dts', '-O', 'dtb', '-o', str(trees['reserved'])],
                       input=source, text=True, check=True)
    else:
        print('host reservation case skipped: dtc not found')
    garbage = temp / 'garbage.dtb'
    garbage.write_bytes(b'\xd0\x0d\xfe\xed' + b'\xff' * 60)
    for mode, alignment in (('off', 4096), ('identity', BLOCK)):
        harness = temp / f'environment-{mode}'
        flags = ['-DQ9A_IDENTITY_MMU=1'] if mode == 'identity' else []
        subprocess.run([cc, '-std=c11', '-O1', '-g', '-fsanitize=address,undefined', '-Wall', '-Wextra', '-Werror',
                        *flags, '-I' + str(arm),'-I'+str(arm.parents[1]/'native'),'-I'+str(arm.parents[1]/'core'), str(arm / 'tests/boot/environment_host.c'),
                        str(arm / 'boot/environment.c'), str(arm.parents[1] / 'core/fdt/memory.c'), '-o', str(harness)],
                       check=True, env=env)

        def down(value):
            return value & ~(alignment - 1)

        def up(value):
            return (value + alignment - 1) & ~(alignment - 1)

        sizes = {'64M': 64 * MiB, '128M': 128 * MiB, '129M': 129 * MiB, '256M': 256 * MiB, '5G': 5 << 30}
        for name, size in sizes.items():
            context, ranges = host_ranges(harness, trees[name])
            expected = [(RESERVED_END, down(min(RAM_BASE + size, USABLE_LIMIT)))]
            assert context and ranges == expected, (mode, name, ranges, expected)
        if 'reserved' in trees:
            context, ranges = host_ranges(harness, trees['reserved'])
            expected = [(RESERVED_END, 0x42000000), (up(0x42100000), RAM_BASE + 256 * MiB)]
            assert context and ranges == expected, (mode, 'reserved', ranges, expected)
        for name, tree in (('missing', '-'), ('garbage', garbage)):
            result = subprocess.run([str(harness),str(tree)],capture_output=True,text=True)
            assert result.returncode==1 and result.stdout.strip()=='invalid', (mode,name,result.stdout)
        print(f'host {mode}: QEMU trees, alignment, 4-GiB limit, reservations and invalid-map rejection passed')


def expect(process, marker, timeout=30):
    selector = selectors.DefaultSelector()
    selector.register(process.stdout, selectors.EVENT_READ)
    data = bytearray()
    deadline = time.monotonic() + timeout
    while marker not in data:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not selector.select(remaining):
            raise AssertionError(f'missing {marker!r}: {bytes(data)!r}')
        part = os.read(process.stdout.fileno(), 65536)
        if not part:
            raise AssertionError(f'QEMU exited while waiting for {marker!r}: {bytes(data)!r}')
        data.extend(part)
    selector.close()
    return bytes(data)


def free_bytes(image, root, size):
    escaped = str(root).replace(',', ',,')
    process = subprocess.Popen([str(qemu), '-machine', 'virt,gic-version=2', '-accel', 'tcg', '-cpu', 'cortex-a72',
                                '-smp', '1', '-m', size, '-kernel', str(image), '-nographic', '-nic', 'none',
                                '-device', f'q9-dhf,root={escaped},readonly=on'],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        expect(process, b'q9$ ')
        process.stdin.write(b'mfree\r')
        process.stdin.flush()
        output = expect(process, b'q9$ ').decode(errors='replace')
    finally:
        process.kill()
        process.wait()
    match = re.search(r'free RAM:\s+([0-9.]+) (KB|MB|GB)', output)
    assert match, output
    return float(match.group(1)) * {'KB': 1 << 10, 'MB': MiB, 'GB': 1 << 30}[match.group(2)]


def qemu_tests(temp):
    for mode, sizes in (('identity', ('64M', '128M', '256M', '512M')), ('off', ('64M', '128M', '256M'))):
        build = temp / f'build-{mode}'
        env = dict(os.environ, Q9A_MMU=mode, Q9A_DHF='1')
        env['PATH'] = '/opt/homebrew/opt/llvm/bin:' + env.get('PATH', '')
        env.pop('Q9A_DD_CONFIG', None)
        subprocess.run(['sh', str(arm / 'build.sh'), str(build)], env=env, check=True, stdout=subprocess.DEVNULL)
        free = {size: free_bytes(build / 'q9boot.elf', build / 'rootfs/DD', size) for size in sizes}
        for size, value in free.items():
            configured = int(size[:-1]) * MiB
            # mfree prints two decimals; allow its rounding only.
            assert abs((value - free['128M']) - (configured - 128 * MiB)) < 0.02 * MiB, (mode, free)
        print(f'QEMU {mode}: ' + ', '.join(f'-m {s}: {v / MiB:.2f} MiB free' for s, v in free.items()))


with tempfile.TemporaryDirectory(prefix='q9-virt-memory-') as temporary:
    temp = Path(temporary)
    host_tests(temp)
    if "--host-only" not in sys.argv:qemu_tests(temp)
print('PASS loader RAM discovery from the device tree' + (' (host only)' if '--host-only' in sys.argv else ''))
