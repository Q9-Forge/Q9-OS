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
                assert b"4 packets transmitted, 4 received, 0% packet loss" in result, result
                assert b"Frames RX" in exchange(vm, "netstat")
                result = exchange(vm, "ping -c 2 10.0.2.2")
                assert b"PING 10.0.2.2 (10.0.2.2)" in result and b"icmp_seq=2 ttl=" in result, result
                assert b"2 packets transmitted, 2 received, 0% packet loss" in result, result
                # The user network has no such host, so the only request stays unanswered.
                result = exchange(vm, "ping -c 1 10.0.2.99")
                assert b"Request timeout for icmp_seq=1" in result and b"100% packet loss" in result, result
            assert b"alive" in exchange(vm,"echo alive")
            print("PASS", nic)
        finally:
            vm.kill()
