"""Bring up the shared network stack on QEMU's private Ethernet link."""
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/"tools/image/x86"))
from test_usb import exchange

out = Path(sys.argv[1])
for nic in ("user,model=e1000", "none"):
    args = ["qemu-system-x86_64", "-cpu", "max", "-m", "8192", "-kernel", out/"shell.elf",
            "-initrd", out/"q9boot", "-nodefaults", "-display", "none", "-serial", "stdio",
            "-no-reboot", "-nic", nic]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            exchange(vm)
            result = exchange(vm, "ping")
            if nic == "none":
                assert b"Cannot open /net" in result, result
            else:
                assert b"Gateway reply in" in result, result
                assert b"Frames RX" in exchange(vm, "netstat")
                assert b"Gateway reply in" in exchange(vm, "ping")
            assert b"alive" in exchange(vm,"echo alive")
            print("PASS", nic)
        finally:
            vm.kill()
