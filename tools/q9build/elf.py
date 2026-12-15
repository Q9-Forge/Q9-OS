"""Little-endian ELF input and Q9 native module records."""
import struct
from .module_format import FORMAT_REVISION, HEADER_SIZE, seal

SHT_RELA = 4
SHT_NOBITS = 8


class ELF:
    def __init__(self, raw, machine):
        wide = self.bits == 64
        ident = b"\x7fELF" + bytes([2 if wide else 1, 1])
        if len(raw) < (64 if wide else 52) or raw[:6] != ident or struct.unpack_from("<H", raw, 18)[0] != machine:
            raise ValueError(f"expected little-endian ELF{self.bits} machine {machine}")
        self.raw = raw
        base = struct.unpack_from("<Q" if wide else "<I", raw, 40 if wide else 32)[0]
        stride, count, names = struct.unpack_from("<HHH", raw, 58 if wide else 46)
        layout = struct.Struct("<IIQQQQIIQQ" if wide else "<10I")
        if stride != layout.size or names >= count or base + count*stride > len(raw):
            raise ValueError("invalid ELF section table")
        self.sections = [layout.unpack_from(raw, base+i*stride) for i in range(count)]
        for section in self.sections:
            if section[1] != SHT_NOBITS and section[4] + section[5] > len(raw):
                raise ValueError("truncated ELF section")
        strings = self.bytes(self.sections[names])
        self.names = [strings[s[0]:].split(b"\0", 1)[0].decode()
                      for s in self.sections]
        self.by_name = dict(zip(self.names, self.sections))
        self.symbol_tables = {}
        for index, section in enumerate(self.sections):
            if section[1] == 2:
                self.symbol_tables[index] = self._symbols(section)

    def bytes(self, section):
        if section[1] == SHT_NOBITS:
            return b""
        return self.raw[section[4]:section[4]+section[5]]

    def _symbols(self, section):
        raw = self.bytes(section)
        strings = self.bytes(self.sections[section[6]])
        out = []
        for pos in range(0, len(raw), section[9]):
            if self.bits == 64:
                name, info, other, shndx, value, size = struct.unpack_from("<IBBHQQ", raw, pos)
            else:
                name, value, size, info, other, shndx = struct.unpack_from("<IIIBBH", raw, pos)
            label = strings[name:].split(b"\0", 1)[0].decode() if name else ""
            out.append((label, info, other, shndx, value, size))
        return out

    def symbols(self, section_index):
        return self.symbol_tables[section_index]


class ELF32(ELF):
    bits = 32

    def relocations(self):
        for section in self.sections:
            if section[1] not in (9, SHT_RELA) or not self.sections[section[7]][2] & 2:
                continue
            symbols = self.symbols(section[6])
            for pos in range(section[4], section[4]+section[5], section[9]):
                place, info = struct.unpack_from("<II", self.raw, pos)
                addend = struct.unpack_from("<i", self.raw, pos+8)[0] if section[1] == SHT_RELA else None
                yield self.names[section[7]], place, info & 255, symbols[info >> 8], addend


class ELF64(ELF):
    bits = 64

    def relocations(self):
        for section in self.sections:
            if section[1] != SHT_RELA:
                continue
            symbols = self.symbols(section[6])
            for pos in range(section[4], section[4]+section[5], section[9]):
                place, info, addend = struct.unpack_from("<QQq", self.raw, pos)
                yield (self.names[section[7]], place, info & 0xffffffff,
                       symbols[info >> 32], addend)


def reference_list(offsets):
    groups = {}
    for offset in sorted(set(offsets)):
        groups.setdefault(offset >> 16, []).append(offset & 0xffff)
    out = bytearray()
    for high, lows in sorted(groups.items()):
        for first in range(0, len(lows), 65535):
            part = lows[first:first+65535]
            out += struct.pack("<HH", high, len(part))
            out += struct.pack("<"+"H"*len(part), *part)
    return out + bytes(4)


def private_area(elf):
    data = elf.by_name.get(".data")
    bss = elf.by_name.get(".bss")
    start = data[3] if data else (bss[3] if bss else 0)
    initial = bytearray(elf.bytes(data)) if data else bytearray()
    end = max(start + len(initial), bss[3]+bss[5] if bss else start)
    if end - start > 0x1000000:
        raise ValueError("private data exceeds 16 MiB")
    return start, initial, end - start


def initialized_pointer(data, offset, value, limit, refs, width=8):
    if offset % width or not 0 <= offset <= len(data)-width:
        raise ValueError("initialized pointer is outside aligned .data")
    if not 0 <= value <= limit:
        raise ValueError("initialized pointer target outside image/data")
    struct.pack_into({4: "<I", 8: "<Q"}[width], data, offset, value)
    refs.append(offset)


def pack_program(module, name_offset, sync, stack_size, data, data_size,
                 code_refs, data_refs, data_bias=0, second_bias=0, kind=0x0101, attributes=0x8000, data_offset=0):
    """Append idata/idref tables to an image with reserved header space."""
    if not 0 <= data_offset <= data_size - len(data) or not HEADER_SIZE <= name_offset < len(module):
        raise ValueError("invalid initialized data or module name offset")
    idata = len(module)
    module += struct.pack("<II", data_offset, len(data)) + data
    idref = len(module)
    module += reference_list(code_refs) + reference_list(data_refs)
    module += bytes((-len(module)-4) % 16 + 4)
    struct.pack_into("<HHI", module, 0, sync, FORMAT_REVISION, len(module))
    struct.pack_into("<I", module, 0x0c, name_offset)
    struct.pack_into("<HHHH", module, 0x10, 0x555, kind, attributes, 1)
    struct.pack_into("<IIII", module, 0x24, HEADER_SIZE, 0, data_size, stack_size)
    struct.pack_into("<IIII", module, 0x34, idata, idref, 0, 0)
    struct.pack_into("<II", module, 0x44, data_bias, second_bias)
    return seal(module)
