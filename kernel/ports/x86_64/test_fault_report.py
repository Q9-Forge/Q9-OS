"""Verify the native process fault report and recovery of the parent shell."""
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

repo = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(repo / "tools"), str(repo / "tools/image/x86")]
from q9build.elf import pack_program
from q9build.module_format import HEADER_SIZE, X86_64_MODULE_SYNC
from test_usb import exchange


def fault_module(name, code):
    # Native x86-64 execution profile. Jump over it directly to the fault.
    profile = struct.pack("<4sIQQ", b"\xeb\x16\x90\x90", 0, 0x4942413436413951, 0xa647)
    image = bytearray(HEADER_SIZE) + profile + code
    name_offset = len(image)
    image += name.encode("ascii") + b"\0"
    return pack_program(image, name_offset, X86_64_MODULE_SYNC, 16384, b"", 0, [], [])


def test(out, work):
    cases = (
        ("faultud", bytes.fromhex("0f0b"), b"invalid opcode", b"06"),
        ("faultdiv", bytes.fromhex("31d2 b801000000 31c9 f7f1"), b"divide error", b"00"),
        ("faultpage", bytes.fromhex("48b80000000000400000 c70001000000"), b"page fault", b"0E"),
    )
    stream = work / "faults.boot"
    stream.write_bytes((out / "q9boot").read_bytes() +
                       b"".join(fault_module(name, code) for name, code, _, _ in cases))
    args = ["qemu-system-x86_64", "-machine", "pc", "-cpu", "max", "-m", "128",
            "-kernel", out / "shell.elf", "-initrd", stream, "-nodefaults",
            "-display", "none", "-serial", "stdio", "-nic", "none", "-no-reboot"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            assert b"Q9-OS/x86-64" in exchange(vm)
            for name, _, reason, number in cases:
                data = exchange(vm, name)
                match = re.search(rb"Q9 x86-64: process fault at 0x([0-9A-F]{16}): " +
                                  name.encode("ascii") + rb" \(PID ([1-9][0-9]*)\), " +
                                  reason + rb" \(code 0x" + number + rb"\)\n", data)
                assert match and int(match[1], 16) and int(match[2]) > 1, data
                print(match[0].decode().strip())
                assert b"\nalive\n" in exchange(vm, "echo alive")
        finally:
            vm.terminate()
            vm.wait(timeout=5)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="q9-fault-") as tmp:
        test(Path(sys.argv[1]).resolve(), Path(tmp))
