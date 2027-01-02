"""Boot the Mac Pro GPT USB image through IA32 OVMF on an emulated Core 2."""

import argparse
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile

from test_disk import exchange
from q9_qmp import qmp


def test(image, firmware, work):
    variables = work / "vars.fd"
    shutil.copyfile(firmware / "edk2-i386-vars.fd", variables)
    monitor = work / "qmp"
    args = ["qemu-system-x86_64", "-m", "1024", "-machine", "q35", "-cpu", "Conroe",
            "-nodefaults", "-device", "VGA,vgamem_mb=4", "-device", "qemu-xhci,id=usb",
            "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}/edk2-i386-code.fd",
            "-drive", f"if=pflash,format=raw,file={variables}",
            "-drive", f"if=none,format=raw,readonly=on,file={image},id=esp",
            "-device", "usb-storage,bus=usb.0,drive=esp,bootindex=1",
            "-display", "none", "-serial", "stdio", "-nic", "none", "-no-reboot",
            "-qmp", f"unix:{monitor},server,nowait", "-monitor", "none"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            boot = exchange(vm, timeout=60)
            assert b"GOP active 1024x768" in boot, boot
            assert b"Q9 kernel initialized on Mac Pro 1,1" in boot, boot
            memory = exchange(vm, "mfree -s")
            assert b"Total RAM" in memory, memory
            assert b"mfree" in exchange(vm, "mdir")

            frame = work / "frame.ppm"
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(10)
                sock.connect(str(monitor))
                with sock.makefile("rwb") as stream:
                    qmp(stream)("screendump", filename=str(frame))
            magic, size, depth, pixels = frame.read_bytes().split(b"\n", 3)
            assert (magic, size, depth) == (b"P6", b"1024 768", b"255")
            assert len(pixels) == 1024 * 768 * 3 and len(set(pixels)) > 1
        finally:
            vm.kill()
    print(memory.decode(errors="replace").strip())
    print("PASS IA32 USB discovery, x86-64 Q9 shell, RAM, and framebuffer")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("firmware", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="q9-macpro-") as tmp:
        test(args.image.resolve(), args.firmware.resolve(), Path(tmp))
