"""Boot Q9 through UEFI, check its SATA volume and verify actual display size."""

import argparse
from pathlib import Path
import shutil
import struct
import socket
import subprocess
import tempfile

from test_disk import exchange, fat, prepare, START
from q9_qmp import qmp
from resident_integrity import resident_snapshot, assert_resident_unchanged
from q9build.module_format import seal

NATIVE_PANEL = (1680, 1050)


def directory_growth_modules(descriptor):
    """A bundle larger than the native runtime's initial 64-entry table."""
    offset = struct.unpack_from("<I", descriptor, 12)[0]
    assert descriptor[offset:offset+5] == b"term\0"
    modules = []
    for number in range(65):
        module = bytearray(descriptor)
        module[offset:offset+4] = f"v{number:03d}".encode()
        modules.append(seal(module))
    return b"".join(modules)


def verify_kernel_after_directory_growth(vm):
    def command(line):
        return exchange(vm, line, timeout=30)
    before = resident_snapshot(command, transient_mdir=True)
    loaded = exchange(vm, "load -d /dd/crcmods", timeout=30)
    assert b"Error #" not in loaded, loaded
    names = set(exchange(vm, "mdir -u").split())
    assert all(f"v{number:03d}".encode() in names for number in range(65)), names
    after = resident_snapshot(command, transient_mdir=True)
    assert_resident_unchanged(before, after)
    assert all(f"v{n:03d}" in after for n in range(65))
    print(f"PASS CRC and parity for all {len(after)} checked resident modules after table growth")


def test(build, firmware, work, expected, *, integrity_only=False):
    root = build / "rootfs"
    disk = work / "disk.img"
    prepare(disk)
    files = {p.relative_to(root).as_posix(): p.read_bytes()
             for p in (root / "Q9X64").rglob("*") if p.is_file()}
    files["Q9X64/UEFIPROOF"] = b"UEFI SATA readback\r"
    if expected == (1024, 768):
        files["Q9X64/crcmods"] = directory_growth_modules((build / "modules/term.mod").read_bytes())
    with fat(files, work).open("rb") as src, disk.open("r+b") as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], "little") * 512)
        dst.seek(START * 512)
        shutil.copyfileobj(src, dst)

    esp = work / "esp"
    loader = esp / "EFI/BOOT/BOOTX64.EFI"
    loader.parent.mkdir(parents=True)
    shutil.copyfile(build / "q9x64.efi", loader)
    variables = work / "vars.fd"
    shutil.copyfile(firmware / "edk2-i386-vars.fd", variables)
    card = {(3840, 2160): "VGA,vgamem_mb=64,xres=3840,yres=2160",
            NATIVE_PANEL: "VGA,vgamem_mb=64,xres=1680,yres=1050",
            (1920, 1080): "VGA",
            (1024, 768): "VGA,vgamem_mb=4"}[expected]
    args = ["qemu-system-x86_64", "-m", "1024", "-machine", "q35", "-cpu", "max",
            "-nodefaults", "-device", card,
            "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}/edk2-x86_64-code.fd",
            "-drive", f"if=pflash,format=raw,file={variables}",
            "-drive", f"if=none,format=raw,file={disk},id=q9",
            "-device", "ide-hd,drive=q9,bus=ide.0",
            "-drive", f"if=none,format=raw,file=fat:{esp},snapshot=on,id=esp",
            "-device", "ide-hd,drive=esp,bus=ide.1,bootindex=1",
            "-display", "none", "-serial", "stdio", "-nic", "user,model=e1000",
            "-qmp", f"unix:{work}/qmp,server,nowait", "-no-reboot", "-monitor", "none"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            boot = exchange(vm, timeout=40)
            assert b"GOP active %dx%d" % expected in boot, boot
            assert b"Q9-OS/x86-64 0.2" in boot, boot
            assert b"embedded x86-64 recovery" not in boot, boot
            assert b"UEFI SATA readback" in exchange(vm, "list /dd/UEFIPROOF")
            if expected == (1024, 768):
                verify_kernel_after_directory_growth(vm)
            if integrity_only:
                return
            assert b"Gateway reply" in exchange(vm, "ping", timeout=35)
            if expected == NATIVE_PANEL:
                # Select WinMan background palette entry 4, then clear /w1.
                reply = exchange(vm, "display 1b 33 04 0c")
                assert b"Error #" not in reply, reply
            else:
                assert b"+" in exchange(vm, "fbrowse /dd <>>>/w &")

            frame = work / "frame.ppm"
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(10)
                sock.connect(str(work / "qmp"))
                with sock.makefile("rwb") as stream:
                    qmp(stream)("screendump", filename=str(frame))
            with frame.open("rb") as image:
                assert image.readline() == b"P6\n"
                assert image.readline() == b"%d %d\n" % expected
                if expected == NATIVE_PANEL:
                    assert image.readline() == b"255\n"
                    assert image.read().count(bytes.fromhex("c03030")) > 10000, (
                        "GOP selected 1680×1050, but WinMan's background never reached the framebuffer"
                    )
        finally:
            vm.kill()
    desktop = "WinMan framebuffer" if expected == NATIVE_PANEL else "Files"
    print("PASS UEFI %d×%d, native SATA volume, Ethernet, and %s" % (*expected, desktop))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("--native-panel", action="store_true",
                        help="test the EFI fixture built for 1680×1050")
    parser.add_argument("--integrity-only", action="store_true",
                        help="run the module directory growth regression at 1024×768")
    args = parser.parse_args()
    if args.native_panel:
        sizes = (NATIVE_PANEL,)
    elif args.integrity_only:
        sizes = ((1024, 768),)
    else:
        sizes = ((3840, 2160), (1920, 1080), (1024, 768))
    for size in sizes:
        with tempfile.TemporaryDirectory(prefix="q9-efi-") as tmp:
            test(args.build.resolve(), args.firmware.resolve(), Path(tmp), size,
                 integrity_only=args.integrity_only)
