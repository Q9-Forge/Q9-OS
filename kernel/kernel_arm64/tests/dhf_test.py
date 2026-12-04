#!/usr/bin/env python3
"""Build and boot Q9 ARM64 against the QEMU DHF host filesystem device, also through /h1,
a second name for the same device."""
import os
import selectors
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

arm = Path(__file__).resolve().parents[1]
repository = arm.parents[1]
workspace = repository.parent
qemu = Path(os.environ.get('Q9A_DHF_QEMU', workspace / 'Q9-Flux/Q9-Flux-PI400/build/qemu-system-aarch64'))
if not qemu.is_file():
    raise SystemExit('Build QEMU with the Q9 DHF overlay or set Q9A_DHF_QEMU')


def boot(image, root, readonly=False):
    escaped_root = str(root).replace(',', ',,')
    options = f'q9-dhf,root={escaped_root},readonly={"on" if readonly else "off"}'
    return subprocess.Popen([str(qemu), '-machine', 'virt,gic-version=2', '-accel', 'tcg',
        '-cpu', 'cortex-a72', '-m', '128M', '-kernel', str(image), '-nographic',
        '-nic', 'none', '-device', options], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT)


def expect(process, marker, timeout=15):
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


def command(process, text):
    process.stdin.write(text.encode() + b'\r')
    process.stdin.flush()
    return expect(process, b'q9> ')


def stop(process):
    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()


with tempfile.TemporaryDirectory(prefix='q9-dhf-') as temporary:
    temp = Path(temporary)
    build = temp / 'build'
    env = os.environ.copy()
    env['PATH'] = '/opt/homebrew/opt/llvm/bin:' + env.get('PATH', '')
    env['Q9A_MMU'] = 'identity'
    env['Q9A_DHF'] = '1'
    env['Q9A_RFM_TEST'] = '1'
    env.pop('Q9A_DD_CONFIG', None)
    env['Q9A_EXTRA_DEVICES'] = str(repository / 'driver/remote/dhf/desc/h1.json')
    subprocess.run(['sh', str(arm / 'build.sh'), str(build)], env=env, check=True)
    share = temp / 'share'
    shutil.copytree(build / 'rootfs/DD', share)
    (share / 'hello.txt').write_text('Q9 DHF host file\n')
    (share / 'binary').write_bytes(bytes(range(256)) * 33)
    (share / 'empty').write_bytes(b'')
    (share / 'execute.txt').write_bytes(b'X')
    (share / 'execute.txt').chmod(0o755)
    secret = temp / 'outside-secret'
    secret.write_text('PRIVATE_EXTERNAL_SENTINEL')
    (share / 'escape').symlink_to(secret)

    process = boot(build / 'q9boot.elf', share)
    try:
        expect(process, b'q9> ')
        assert b'Q9 ARM64' in command(process, 'version')
        assert b'hello.txt' in command(process, 'dir /dd')
        assert b'PRIVATE_EXTERNAL_SENTINEL' not in command(process, 'dump /dd/escape')
        assert b'Q9 DHF host file' in command(process, 'dump /dd/hello.txt')
        command(process, 'echo hello > /dd/test.txt')
        assert (share / 'test.txt').read_bytes() == b'hello\r\n'
        assert b'hello' in command(process, 'dump /dd/test.txt')
        command(process, 'echo again > /dd/test.txt')
        assert (share / 'test.txt').read_bytes() == b'again\r\n'
        assert b'test.txt' in command(process, 'dir -e /dd')
        bulk = command(process, 'rfmcheck bulk')
        assert b'RFM bulk PASS' in bulk, bulk
        check = command(process, 'rfmcheck')
        assert b'RFM binary, bounds, inheritance, dup and exit cleanup checks passed' in check, check
        probe = command(process, 'probe file-creation')
        assert b'file creation PASS' in probe, probe
        assert (share / 'native-dir').stat().st_mode & 0o777 == 0o754
        assert (share / 'sized-file').stat().st_mode & 0o777 == 0o645
        assert (share / 'change-size').stat().st_mode & 0o777 == 0o640
        command(process, 'makdir /dd/demo')
        assert (share / 'demo').is_dir()
        process.stdin.write(b'deldir /dd/demo\r')
        process.stdin.flush()
        expect(process, b'Delete, List, or Quit')
        process.stdin.write(b'd\r')
        process.stdin.flush()
        assert b'Removed directory' in expect(process, b'q9> ')
        assert not (share / 'demo').exists()
        command(process, 'del /dd/test.txt')
        assert not (share / 'test.txt').exists()
        # /h1 names the same DHF device: it shares the drive and its host handles.
        assert b'hello.txt' in command(process, 'dir /h1')
        command(process, 'echo alias > /h1/alias.txt')
        assert (share / 'alias.txt').read_bytes() == b'alias\r\n'
        assert b'alias' in command(process, 'dump /dd/alias.txt')
        command(process, 'makdir /h1/aliasdir')
        assert (share / 'aliasdir').is_dir()
        command(process, 'del /h1/alias.txt')
        assert not (share / 'alias.txt').exists()
        (share / 'aliasdir').rmdir()
        process.stdin.write(b'halt\r')
        process.stdin.flush()
        expect(process, b'Shutting down')
    finally:
        stop(process)

    process = boot(build / 'q9boot.elf', share, readonly=True)
    try:
        expect(process, b'q9> ')
        assert b'hello.txt' in command(process, 'dir /dd')
        output = command(process, 'echo forbidden > /dd/blocked.txt')
        assert not (share / 'blocked.txt').exists(), output
        output = command(process, 'echo forbidden > /h1/blocked.txt')
        assert not (share / 'blocked.txt').exists(), output
    finally:
        stop(process)
print('PASS Q9 ARM64 DHF boot, host read/write, directory operations, read-only mode and the /h1 alias')
