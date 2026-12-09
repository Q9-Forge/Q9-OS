#!/usr/bin/env python3
"""Seal the Q9 system-module header embedded in the Multiboot kernel ELF."""
from pathlib import Path
import struct
import sys


def symbols(elf):
    import subprocess
    nm = subprocess.check_output(["llvm-nm", "-n", str(elf)], text=True)
    return {row.split()[-1]: int(row.split()[0], 16)
            for row in nm.splitlines()
            if len(row.split()) == 3 and row.split()[0].isalnum()}


def main(path):
    elf = Path(path)
    image = bytearray(elf.read_bytes())
    if image[:4] != b"\x7fELF" or image[4] != 1 or image[5] != 1:
        raise SystemExit(f"{elf}: expected little-endian ELF32")
    fields = struct.unpack_from("<16sHHIIIIIHHHHHH", image)
    phoff, phentsize, phnum = fields[5], fields[9], fields[10]
    syms = symbols(elf)
    start = syms["Q9X_KernelModule"]
    end = syms["__kernel_file_end"]
    size = end - start
    if size < 0x58 + 7:
        raise SystemExit("embedded kernel module is too small")

    file_offset = None
    for index in range(phnum):
        offset = phoff + index * phentsize
        p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from(
            "<IIIIIIII", image, offset)
        if p_type == 1 and p_vaddr <= start and start + 0x58 <= p_vaddr + p_filesz:
            file_offset = p_offset + start - p_vaddr
            break
    if file_offset is None:
        raise SystemExit("kernel module header is not in a loadable ELF segment")

    header = bytearray(image[file_offset:file_offset + 0x58])
    struct.pack_into("<I", header, 4, size)
    struct.pack_into("<H", header, 0x56, 0)
    parity = 0
    for (word,) in struct.iter_unpack("<H", header):
        parity ^= word
    struct.pack_into("<H", header, 0x56, parity ^ 0xFFFF)
    entry = syms["Q9X_KernelMain"] - start
    if (struct.unpack_from("<HHI", header, 0) != (0x4AFC, 2, size) or
            struct.unpack_from("<I", header, 0x0C)[0] != 0x58 or
            struct.unpack_from("<H", header, 0x12)[0] != 0x0C01 or
            struct.unpack_from("<I", header, 0x24)[0] != entry or
            not 0x58 <= entry < size or
            bytes(image[file_offset + 0x58:file_offset + 0x5F]) != b"kernel\0"):
        raise SystemExit("embedded kernel module header failed validation")
    xor = 0
    for (word,) in struct.iter_unpack("<H", header):
        xor ^= word
    if xor != 0xFFFF:
        raise SystemExit("embedded kernel module parity failed")
    image[file_offset:file_offset + 0x58] = header
    elf.write_bytes(image)
    print(f"sealed kernel module header ({size} bytes)")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: q9x86_kernelmodfix.py q9kernel.elf")
    main(sys.argv[1])
