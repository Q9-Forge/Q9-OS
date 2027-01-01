"""Test the BLE HID input boundary without a radio."""
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

tests = Path(__file__).resolve().parent
root = tests.parents[2]
cc = [os.getenv("Q9A_HOST_CC", "cc"), "-std=c11", "-Wall", "-Wextra",
      "-Werror", "-fsanitize=address,undefined"]
with TemporaryDirectory(prefix="q9-hog-") as directory:
    for name in ("hog_input_test", "service_test"):
        executable = Path(directory) / name
        subprocess.run([*cc, tests / (name + ".c"),
                        tests.parent / "service.c", tests.parent / "hog_input.c",
                        root / "driver/input/hid.c", "-o", executable], check=True)
        subprocess.run([executable], check=True)
    executable = Path(directory) / 'classic_test'
    subprocess.run([*cc, tests / 'classic_test.c', tests.parent / 'classic.c', tests.parent / 'classic_hci.c',
                    tests.parent / 'bonds.c', tests.parent / 'service.c',
                    tests.parent / 'hog_input.c', root / 'driver/input/hid.c',
                    '-o', executable], check=True)
    subprocess.run([executable], check=True)
    usb = root / "driver/bluetooth"
    executable = Path(directory) / "usb_hci_test"
    subprocess.run([*cc, tests / "usb_hci_test.c", usb / "usb_hci.c",
                    usb / "usb_host.c", usb / "usb_register.c", root / "driver/usb/host/bus.c",
                    root / "driver/input/hid.c", "-o", executable], check=True)
    subprocess.run([executable], check=True)
    executable = Path(directory) / 'bt_ioman'
    subprocess.run([*cc, '-I', root / 'include', tests / 'ioman_test.c',
                    tests.parent / 'ioman.c', tests.parent / 'hci_path.c', usb / 'usb_hci.c', '-o', executable], check=True)
    subprocess.run([executable], check=True)
