"""Test the bond journal with wolfCrypt and a simulated NimBLE database."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

tests = Path(__file__).resolve().parent
bluetooth = tests.parent
root = tests.parents[2]
nimble, wolf_source, wolf_build = map(Path, sys.argv[1:])

nimble_headers = [nimble / path for path in (
    'porting/npl/dummy/include', 'porting/nimble/include', 'nimble/include',
    'nimble/host/include', 'nimble/transport/include',
)]
headers = [arg for path in (*nimble_headers, wolf_build, wolf_source)
           for arg in ('-isystem', path)]
discard_unused = '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections'
with TemporaryDirectory(prefix='q9-bond-crypto-') as directory:
    executable = Path(directory) / 'test_bond_crypto'
    subprocess.run([os.getenv('Q9A_HOST_CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra',
                    '-Werror', '-ffunction-sections', '-fdata-sections', discard_unused,
                    *headers, '-I', root / 'driver/input', '-I', root / 'include', tests / 'test_bond_crypto.c',
                    bluetooth / 'bonds.c', bluetooth / 'bond_wolf.c', bluetooth / 'nimble_bonds.c',
                    *(bluetooth / name for name in ('classic_vault.c', 'classic_runtime.c', 'classic_hci.c',
                                                  'classic_device.c', 'classic.c', 'device.c',
                                                  'service.c', 'hog_input.c')),
                    root / 'driver/bluetooth/usb_hci.c', root / 'driver/input/hid.c',
                    wolf_build / 'libwolfssl.a', '-o', executable], check=True)
    subprocess.run([executable], check=True)
    executable = Path(directory) / 'test_nimble_hci'
    subprocess.run([os.getenv('Q9A_HOST_CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra',
                    '-Werror', '-ffunction-sections', '-fdata-sections', discard_unused,
                    '-fsanitize=address,undefined', *headers, tests / 'nimble_hci_test.c',
                    bluetooth / 'nimble_hci.c', bluetooth / 'nimble_usb_worker.c',
                    root / 'driver/bluetooth/usb_hci.c', '-o', executable], check=True)
    subprocess.run([executable], check=True)
    npl = bluetooth / 'npl'
    for name, sources in (
        ('npl_test', [tests / 'npl_test.c', npl / 'runtime.c']),
        ('nimble_worker_test', [tests / 'nimble_worker_test.c', bluetooth / 'nimble_worker.c',
                                bluetooth / 'service.c', bluetooth / 'hog_input.c', root / 'driver/input/hid.c',
                                bluetooth / 'nimble_device.c', bluetooth / 'device.c', bluetooth / 'ioman.c', bluetooth / 'hci_path.c', root / 'driver/bluetooth/usb_hci.c', bluetooth / 'bonds.c']),
        ('nimble_hid_test', [tests / 'nimble_hid_test.c', bluetooth / 'nimble_hid.c',
                             bluetooth / 'nimble_subscribe.c', bluetooth / 'hog_input.c', root / 'driver/input/hid.c']),
    ):
        executable = Path(directory) / name
        subprocess.run([os.getenv('Q9A_HOST_CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra',
                        '-Werror', '-ffunction-sections', '-fdata-sections', discard_unused,
                        '-fsanitize=address,undefined', '-I', npl / 'include', '-I', root / 'include', *headers,
                        *sources, '-o', executable], check=True)
        subprocess.run([executable], check=True)
