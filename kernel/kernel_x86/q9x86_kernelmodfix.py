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


def crc24(data):
    crc = 0xFFFFFF
    for value in data:
        crc ^= value << 16
        for _ in range(8):
            crc = ((crc << 1) ^ (0x800063 if crc & 0x800000 else 0)) & 0xFFFFFF
    return crc


def load_span(image, segments, start, size):
    result = bytearray(size)
    end = start + size
    for offset, address, file_size in segments:
        lo, hi = max(start, address), min(end, address + file_size)
        if lo < hi:
            result[lo-start:hi-start] = image[offset+lo-address:offset+hi-address]
    return result


def file_offset_for(segments, address, size):
    for offset, base, file_size in segments:
        if base <= address and address + size <= base + file_size:
            return offset + address - base
    raise SystemExit("kernel module trailer is not in a loadable ELF segment")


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

    segments = []
    for index in range(phnum):
        offset = phoff + index * phentsize
        p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from(
            "<IIIIIIII", image, offset)
        if p_type == 1:
            segments.append((p_offset, p_vaddr, p_filesz))
    file_offset = file_offset_for(segments, start, 0x58)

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
    module = load_span(image, segments, start, size)
    if module[-4] != 0:
        raise SystemExit("kernel module CRC trailer must start with zero")
    crc = crc24(module[:-4] + b"\x00") ^ 0xFFFFFF
    module[-3:] = bytes((crc >> 16, (crc >> 8) & 0xFF, crc & 0xFF))
    if crc24(module) != 0x800FE3:
        raise SystemExit("kernel module CRC failed validation")
    crc_offset = file_offset_for(segments, end - 4, 4)
    image[crc_offset:crc_offset + 4] = module[-4:]
    elf.write_bytes(image)
    if flat_path:
        Path(flat_path).write_bytes(module)
        print(f"wrote standalone kernel module ({size} bytes)")
    if memory_path:
        Path(memory_path).write_text(f"{memory_end - start}\n")
    print(f"sealed kernel module header ({size} bytes)")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3, 4):
        raise SystemExit("usage: q9x86_kernelmodfix.py q9kernel.elf [kernel.mod [kernel.ramsize]]")
    main(sys.argv[1], sys.argv[2] if len(sys.argv) >= 3 else None,
         sys.argv[3] if len(sys.argv) >= 4 else None)
