"""Compare serial update costs when a file grows across an RBF sector."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'common'))
from extract_rbf_file import Rbf
from serial_install import BLOCK

HERE = Path(__file__).resolve().parent


def changed(a, b):
    assert len(a) == len(b)
    return [i // BLOCK for i in range(0, len(a), BLOCK)
            if a[i:i+BLOCK] != b[i:i+BLOCK]]


def build(root, aligned, programs, boot):
    image = root / 'disk.img'
    args = [sys.executable, str(HERE / 'mk_rbf_disk.py'), '-o', str(image),
            '--q9boot', str(boot), '--serial-shell', '--console-font',
            str(HERE.parents[2] / 'driver/video/winman/fonts/console.fnt')]
    if aligned:
        args.append('--usb-layout')
    for path in programs:
        args.extend(['--cmd', str(path)])
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
    disk = Rbf(image)
    for path in programs:
        assert disk.read_path('/dd/CMDS/' + path.name) == path.read_bytes()
    assert disk.read_path('/dd/q9boot') == boot.read_bytes()
    assert disk.read_path('/dd/startup').endswith(b'\r')
    return image.read_bytes()


def test():
    with TemporaryDirectory() as work:
        root = Path(work)
        boot = root / 'q9boot'
        boot.write_bytes(b'A' * 190000)
        programs = [root / f'cmd{i}' for i in range(44)]
        for i, path in enumerate(programs):
            path.write_bytes(bytes([i + 1]) * (20000 if i % 10 == 0 else 12000))
        for aligned in (False, True):
            original = programs[1].read_bytes()
            first = build(root, aligned, programs, boot)
            programs[1].write_bytes(original + b'x' * 1024)
            second = build(root, aligned, programs, boot)
            programs[1].write_bytes(original)
            delta = changed(first, second)
            print('Aligned' if aligned else 'Packed', 'command growth:', len(delta), 'blocks')
            if aligned:
                assert delta == [0, 33], delta
                assert first == build(root, True, programs, boot)
                boot.write_bytes(boot.read_bytes() + b'x' * 1024)
                delta = changed(first, build(root, True, programs, boot))
                assert len(delta) <= 3 and max(delta) < 32, delta
            else:
                assert len(delta) > 20


if __name__ == '__main__':
    test()
