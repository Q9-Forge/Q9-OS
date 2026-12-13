"""Little-endian ELF64 input and Q9 native program records for 64-bit ports."""
import struct
from .module_format import FORMAT_REVISION, HEADER_SIZE, seal

SHT_RELA = 4
SHT_NOBITS = 8


class ELF64:
    def __init__(self, raw, machine):
        if len(raw) < 64 or raw[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", raw, 18)[0] != machine:
            raise ValueError(f"expected little-endian ELF64 machine {machine}")
        self.raw = raw
        base = struct.unpack_from("<Q", raw, 40)[0]
        stride, count, names = struct.unpack_from("<HHH", raw, 58)
        self.sections = [struct.unpack_from("<IIQQQQIIQQ", raw, base+i*stride)
                         for i in range(count)]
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
            name, info, other, shndx, value, size = struct.unpack_from("<IBBHQQ", raw, pos)
            label = strings[name:].split(b"\0", 1)[0].decode() if name else ""
            out.append((label, info, other, shndx, value, size))
        return out

    def symbols(self, section_index):
        return self.symbol_tables[section_index]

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


def initialized_pointer(data, offset, value, limit, refs):
    if offset % 8 or not 0 <= offset <= len(data)-8:
        raise ValueError("initialized pointer is outside aligned .data")
    if not 0 <= value <= limit:
        raise ValueError("initialized pointer target outside image/data")
    struct.pack_into("<Q", data, offset, value)
    refs.append(offset)


def pack_program(module, name_offset, sync, stack_size, data, data_size,
                 code_refs, data_refs, data_bias=0, second_bias=0):
    """Append idata/idref tables to an image with reserved header space."""
    if len(data) > data_size or not HEADER_SIZE <= name_offset < len(module):
        raise ValueError("invalid initialized data or module name offset")
    idata = len(module)
    module += struct.pack("<II", 0, len(data)) + data
    idref = len(module)
    module += reference_list(code_refs) + reference_list(data_refs)
    module += bytes((-len(module)-4) % 16 + 4)
    struct.pack_into("<HHI", module, 0, sync, FORMAT_REVISION, len(module))
    struct.pack_into("<I", module, 0x0c, name_offset)
    struct.pack_into("<HHHH", module, 0x10, 0x555, 0x0101, 0x8000, 1)
    struct.pack_into("<IIII", module, 0x24, HEADER_SIZE, 0, data_size, stack_size)
    struct.pack_into("<IIII", module, 0x34, idata, idref, 0, 0)
    struct.pack_into("<II", module, 0x44, data_bias, second_bias)
    return seal(module)
