"""Package RV64 PIC programs using Q9's shared idata/idref module profile."""
import struct
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kernel_common.elf64 import ELF64, initialized_pointer, pack_program, private_area
from kernel_common.module_format import RISCV_MODULE_SYNC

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


def build_program(raw, module_name, stack_size=32768, data_bias=None, module_sync=RISCV_MODULE_SYNC):
    elf = ELF64(raw, 243)
    image_section = elf.by_name[".image"]
    image_start = image_section[3]
    image = bytearray(elf.bytes(image_section))
    data_start, data_init, data_size = private_area(elf)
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
            if target_section in (".data", ".bss"):
                initialized_pointer(data_init, offset, target-data_start, data_size, data_refs)
            elif target_section == ".image":
                initialized_pointer(data_init, offset, target-image_start+0x58,
                                    len(image)+0x58-1, code_refs)
            else:
                raise ValueError(f"unsupported initialized pointer target {target_section}")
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

    module = bytearray(0x58)+image
    module += bytes((-len(module)) % 4)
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
    return pack_program(module, name_offset, module_sync, stack_size, data_init, data_size,
                        code_refs, data_refs, data_bias, second_bias)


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
