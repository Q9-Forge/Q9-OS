"""Package RV64 PIC programs using Q9's shared idata/idref module profile."""
import struct
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "kernel_common"))
from module_format import FORMAT_REVISION, MODULE_SYNC, seal

SHT_RELA = 4
SHT_NOBITS = 8
R_RISCV_BRANCH = 16
R_RISCV_JAL = 17
R_RISCV_CALL = 18
R_RISCV_CALL_PLT = 19
R_RISCV_PCREL_HI20 = 23
R_RISCV_PCREL_LO12_I = 24
R_RISCV_PCREL_LO12_S = 25
R_RISCV_64 = 2
R_RISCV_ALIGN = 43
R_RISCV_RVC_BRANCH = 44
R_RISCV_RVC_JUMP = 45
R_RISCV_RELAX = 51


class ELF:
    def __init__(self, raw):
        if raw[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", raw, 18)[0] != 243:
            raise ValueError("expected little-endian ELF64/RISC-V")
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


def _write_u32(data, offset, value):
    struct.pack_into("<I", data, offset, value & 0xffffffff)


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


def build_program(raw, module_name, stack_size=32768, data_bias=None, module_sync=MODULE_SYNC):
    elf = ELF(raw)
    image_section = elf.by_name[".image"]
    data_section = elf.by_name.get(".data")
    bss_section = elf.by_name.get(".bss")
    image_start = image_section[3]
    image = bytearray(elf.bytes(image_section))
    data_start = data_section[3] if data_section else (bss_section[3] if bss_section else 0x10000000)
    data_init = bytearray(elf.bytes(data_section)) if data_section else bytearray()
    data_end = max(data_section[3]+data_section[5] if data_section else data_start,
                   bss_section[3]+bss_section[5] if bss_section else data_start)
    data_size = data_end-data_start
    if data_size > 0x1000000:
        raise ValueError("program private data exceeds Q9 limits")

    code_refs, data_refs = [], []
    high_relocs = {}
    low_relocs = []
    allowed_code = {R_RISCV_BRANCH, R_RISCV_JAL, R_RISCV_CALL, R_RISCV_CALL_PLT,
                    R_RISCV_PCREL_HI20, R_RISCV_PCREL_LO12_I,
                    R_RISCV_PCREL_LO12_S, R_RISCV_RVC_BRANCH,
                    R_RISCV_RVC_JUMP, R_RISCV_ALIGN, R_RISCV_RELAX}
    for section_name, place, kind, symbol, addend in elf.relocations():
        if section_name == ".image":
            if kind == R_RISCV_PCREL_HI20:
                target_section = elf.names[symbol[3]] if symbol[3] < len(elf.names) else ""
                high_relocs[place] = (target_section, symbol[4]+addend-data_start)
            elif kind in (R_RISCV_PCREL_LO12_I, R_RISCV_PCREL_LO12_S):
                low_relocs.append((place, kind, symbol[4]))
            elif kind not in allowed_code:
                raise ValueError(f"unsupported code relocation {kind} at {place:#x}")
        elif section_name == ".data":
            if kind != R_RISCV_64:
                raise ValueError(f"unsupported initialized-data relocation {kind}")
            offset = place-data_start
            target_section = elf.names[symbol[3]] if symbol[3] < len(elf.names) else ""
            target = symbol[4]+addend
            if offset % 8 or offset < 0 or offset > len(data_init)-8:
                raise ValueError("initialized pointer is outside aligned .data")
            if target_section in (".data", ".bss"):
                value = target-data_start
                if not 0 <= value <= data_size:
                    raise ValueError("private data pointer leaves data area")
                data_refs.append(offset)
            elif target_section == ".image":
                value = target-image_start+0x58
                if not 0 <= value < len(image)+0x58:
                    raise ValueError("code pointer leaves module image")
                code_refs.append(offset)
            else:
                raise ValueError(f"unsupported initialized pointer target {target_section}")
            struct.pack_into("<Q", data_init, offset, value)
        elif section_name.startswith(".debug"):
            continue
        else:
            raise ValueError(f"relocation in unsupported section {section_name}")

    references=sorted(set(offset for section,offset in high_relocs.values()
                          if section in (".data", ".bss")))
    if data_bias is None:
        if not references or references[-1]-references[0]<=4094:
            first=references;second=[]
        else:
            split=None
            for index in range(1,len(references)):
                left=references[:index];right=references[index:]
                if left[-1]-left[0]<=4094 and right[-1]-right[0]<=4094:
                    gap=right[0]-left[-1]
                    if split is None or gap>split[0]: split=(gap,index)
            if split is None:
                raise ValueError("private data references do not fit two RV64 data windows")
            first=references[:split[1]];second=references[split[1]:]
        data_bias=(first[0]+first[-1])//2 if first else 0
        second_bias=(second[0]+second[-1])//2 if second else 0
    else:
        second_bias=0
    if (data_bias<0 or data_bias>data_size or second_bias<0 or second_bias>data_size or
        any(min(abs(offset-data_bias),abs(offset-second_bias))>2047 for offset in references)):
        raise ValueError("private data bias is outside the two RV64 reference windows")

    for place, kind, high_place in low_relocs:
        pair = high_relocs.get(high_place)
        if pair is None:
            raise ValueError("PC-relative low relocation has no matching high relocation")
        target_section, data_offset = pair
        if target_section not in (".data", ".bss"):
            continue
        base_register=27
        relative=data_offset-data_bias
        if not -2048 <= relative <= 2047:
            base_register=3
            relative=data_offset-second_bias
        if not -2048 <= relative <= 2047:
            raise ValueError("private data reference exceeds RV64 data windows")
        upper = high_place-image_start
        lower = place-image_start
        if upper < 0 or upper+4 > len(image) or lower < 0 or lower+4 > len(image):
            raise ValueError("data reference instruction leaves executable image")
        auipc = struct.unpack_from("<I", image, upper)[0]
        rd = (auipc >> 7) & 31
        if (auipc & 0x7f) != 0x17:
            raise ValueError("expected AUIPC for private data reference")
        # addi rd,s11,0; the paired load/store/addi gets the private-data offset.
        _write_u32(image, upper, (base_register << 15) | (rd << 7) | 0x13)
        instruction = struct.unpack_from("<I", image, lower)[0]
        if kind == R_RISCV_PCREL_LO12_I:
            if ((instruction >> 15) & 31) != rd:
                raise ValueError("private-data I-type pair uses a different base register")
            instruction = (instruction & 0x000fffff) | ((relative & 0xfff) << 20)
        else:
            if ((instruction >> 15) & 31) != rd:
                raise ValueError("private-data S-type pair uses a different base register")
            instruction = ((instruction & 0x01fff07f) |
                           ((relative & 0xfe0) << 20) | ((relative & 0x1f) << 7))
        _write_u32(image, lower, instruction)

    for place, (target_section, _) in high_relocs.items():
        if target_section in (".data", ".bss") and not any(low[2] == place for low in low_relocs):
            raise ValueError("private-data AUIPC has no matching low relocation")

    if len(data_init) > data_size:
        raise ValueError("initialized data exceeds private data area")
    module = bytearray(0x58)+image
    module += bytes((-len(module)) % 4)
    idata = len(module)
    idref = idata+8+len(data_init)
    module += struct.pack("<II", 0, len(data_init))+data_init
    module += reference_list(code_refs)+reference_list(data_refs)
    module += bytes((-len(module)-4) % 16 + 4)
    symtab = next((i for i, sec in enumerate(elf.sections) if sec[1] == 2), None)
    if symtab is None:
        raise ValueError("ELF has no symbol table")
    names = [s for s in elf.symbols(symtab) if s[0] == "q9a_module_name"]
    if len(names) != 1 or names[0][3] >= len(elf.names):
        raise ValueError("ELF must define q9a_module_name exactly once")
    name_symbol = names[0]
    if elf.names[name_symbol[3]] != ".image":
        raise ValueError("module name must be in immutable image")
    name_offset = name_symbol[4]
    if not image_start <= name_offset < image_start+len(image):
        raise ValueError("module name is outside immutable image")
    struct.pack_into("<HHI", module, 0, module_sync, FORMAT_REVISION, len(module))
    struct.pack_into("<I", module, 0x0c, name_offset)
    struct.pack_into("<HHHH", module, 0x10, 0x555, 0x0101, 0x8000, 1)
    struct.pack_into("<I", module, 0x24, 0x58)
    struct.pack_into("<I", module, 0x2c, data_size)
    struct.pack_into("<I", module, 0x30, stack_size)
    struct.pack_into("<II", module, 0x34, idata, idref)
    struct.pack_into("<I", module, 0x44, data_bias)
    struct.pack_into("<I", module, 0x48, second_bias)
    return seal(module)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf")
    parser.add_argument("output")
    parser.add_argument("name")
    parser.add_argument("--stack", type=int, default=32768)
    parser.add_argument("--data-bias", type=lambda s: int(s, 0), default=0)
    args = parser.parse_args()
    with open(args.elf, "rb") as src:
        result = build_program(src.read(), args.name, args.stack, args.data_bias)
    with open(args.output, "wb") as dst:
        dst.write(result)
