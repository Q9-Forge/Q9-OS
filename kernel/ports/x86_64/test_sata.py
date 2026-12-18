"""Read a volume made by the 32-bit PC port through the native AHCI binding."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/"tools/image/x86"))
from test_q9_volume import prepare, outside, machine, GUID
from test_usb import exchange


def seed(path, image):
    prepare(path)
    with machine(path, image) as vm:
        try:
            exchange(vm)
            assert b"FAT32 mounted" in exchange(vm, "q9format "+str(GUID))
            exchange(vm, "makdir /h0/demo")
            exchange(vm, "echo original >/h0/demo/proof")
            assert b"original" in exchange(vm, "list /h0/demo/proof")
        finally:
            vm.kill()


def run(path, image, valid, reopen=False):
    args = ["qemu-system-x86_64", "-cpu", "max", "-m", "8192", "-nodefaults",
            "-usb", "-drive", f"file={image},if=none,id=u,format=raw,readonly=on",
            "-device", "usb-storage,drive=u,bootindex=1", "-device", "ich9-ahci,id=sata",
            "-drive", f"file={path},if=none,id=d,format=raw", "-device", "ide-hd,drive=d,bus=sata.0",
            "-display", "none", "-serial", "stdio", "-nic", "none", "-no-reboot"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            assert b"x86-64 q9sh ready" in exchange(vm)
            listing = exchange(vm, "dir /h0/demo")
            print(listing, flush=True)
            if not valid:
                assert b"proof" not in listing.lower() and b"error" in listing.lower()
                return
            assert b"proof" in listing.lower()
            assert b"original" in exchange(vm, "list /h0/demo/proof")
            if not reopen:
                assert b"error" not in exchange(vm, "echo changed >/h0/demo/new")
            assert b"changed" in exchange(vm, "list /h0/demo/new")
            if reopen:
                assert b"error" not in exchange(vm, "del /h0/demo/new")
                assert b"new" not in exchange(vm, "dir /h0/demo").lower()
            assert b"original" in exchange(vm, "list /h0/demo/proof")
        finally:
            vm.kill()


with tempfile.TemporaryDirectory() as folder:
    path = Path(folder)/"disk.raw"
    seed(path, Path(sys.argv[2]))
    guard = outside(path)
    run(path, Path(sys.argv[1]), True)
    run(path, Path(sys.argv[1]), True, reopen=True)
    assert guard == outside(path)
    with path.open("r+b") as f:
        f.seek(-512, 2)
        f.write(b"bad GPT!")
    run(path, Path(sys.argv[1]), False)
    print("PASS FAT32 read, persistent write, deletion, neighboring partitions and invalid backup GPT")
