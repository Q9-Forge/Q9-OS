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


def main(path, flat_path=None, memory_path=None):
    elf = Path(path)
    image = bytearray(elf.read_bytes())
    if image[:4] != b"\x7fELF" or image[4] != 1 or image[5] != 1:
        raise SystemExit(f"{elf}: expected little-endian ELF32")
    fields = struct.unpack_from("<16sHHIIIIIHHHHHH", image)
    phoff, phentsize, phnum = fields[5], fields[9], fields[10]
    syms = symbols(elf)
    start = syms["Q9X_KernelModule"]
    end = syms["__kernel_file_end"]
    memory_end = syms["__kernel_end"]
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
    entry = syms["Q9X_Q9BootEntry"] - start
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
    if flat_path:
        flat_size = size
        flat = bytearray(flat_size)
        for index in range(phnum):
            offset = phoff + index * phentsize
            p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from(
                "<IIIIIIII", image, offset)
            if p_type != 1 or p_filesz == 0:
                continue
            lo, hi = max(start, p_vaddr), min(memory_end, p_vaddr + p_filesz)
            if lo < hi:
                flat[lo-start:hi-start] = image[p_offset+lo-p_vaddr:p_offset+hi-p_vaddr]
        h = bytearray(flat[:0x58])
        struct.pack_into("<I", h, 4, flat_size)
        struct.pack_into("<H", h, 0x56, 0)
        parity = 0
        for (word,) in struct.iter_unpack("<H", h):
            parity ^= word
        struct.pack_into("<H", h, 0x56, parity ^ 0xFFFF)
        flat[:0x58] = h
        Path(flat_path).write_bytes(flat)
        print(f"wrote standalone kernel module ({flat_size} bytes)")
    if memory_path:
        Path(memory_path).write_text(f"{memory_end - start}\n")
    print(f"sealed kernel module header ({size} bytes)")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3, 4):
        raise SystemExit("usage: q9x86_kernelmodfix.py q9kernel.elf [kernel.mod [kernel.ramsize]]")
    main(sys.argv[1], sys.argv[2] if len(sys.argv) >= 3 else None,
         sys.argv[3] if len(sys.argv) >= 4 else None)
