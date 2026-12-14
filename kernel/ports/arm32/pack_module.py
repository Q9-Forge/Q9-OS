"""Convert a linked ARM-state ELF with retained relocations to a Q9 system module."""
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.elf import ELF32, initialized_pointer, pack_program, private_area
from q9build.module_format import ARM32_MODULE_SYNC, HEADER_SIZE


def package(raw, name, module_type=0x0c01):
    elf = ELF32(raw, 40)  # EM_ARM
    text = elf.by_name['.text']
    code = bytearray(elf.bytes(text))
    if text[3] or len(code) <= HEADER_SIZE or struct.unpack_from('<I', raw, 24)[0] != HEADER_SIZE:
        raise ValueError('invalid ARM entry')
    for section, label in zip(elf.sections, elf.names):
        if section[2] & 2 and section[5] and label not in ('.text', '.data', '.bss'):
            raise ValueError(f'unhandled allocated section {label}')
    start, data, size = private_area(elf)
    symbols = {s[0]: s[4] for table in elf.symbol_tables.values() for s in table}
    begin, end = (symbols[key] - start for key in ('__got_begin', '__got_end'))
    if not 0 <= begin <= end <= len(data) or (begin | end) & 3:
        raise ValueError('invalid ARM GOT')
    bias = symbols['__pic_base'] - start
    if bias < 0 or bias > begin or any(data[:bias]) or symbols.get('_GLOBAL_OFFSET_TABLE_', start+bias) != start+bias:
        raise ValueError('r9 must address the start of private storage')
    # The linker synthesizes GOT slots without individual ABS32 records.
    # Derive their offsets from GOT_BREL, never from pointer-like integers.
    slots = set()
    pointers = {}
    for target, at, kind, symbol, addend in elf.relocations():
        if target == ".text" and kind == 40:  # R_ARM_V4BX, linker interworking marker
            continue
        if addend is not None or symbol[3] >= len(elf.sections) or not symbol[3]:
            raise ValueError('expected defined ARM REL target')
        section = elf.names[symbol[3]]
        if target == '.text' and kind == 26:  # R_ARM_GOT_BREL
            offset = struct.unpack_from('<I', code, at)[0]
            if offset % 4 or not begin <= offset < end:
                raise ValueError('out-of-range ARM GOT reference')
            slots.add(offset)
        elif target == '.text' and section == '.text' and kind in (3, 28, 29):
            continue  # REL32, CALL, JUMP24 move with the code
        elif target == '.data' and kind == 2 and section in ('.text', '.data', '.bss'):
            offset = at - start
            if offset % 4 or not end <= offset <= len(data)-4 or offset in pointers:
                raise ValueError('invalid ARM ABS32 location')
            pointers[offset] = section
        else:
            raise ValueError(f'unsupported ARM relocation {kind} in {target} to {section}')
    if slots != set(range(begin, end, 4)):
        raise ValueError('missing ARM GOT relocations')
    code_refs, data_refs = [], []
    for offset in sorted(slots | pointers.keys()):
        value = struct.unpack_from('<I', data, offset)[0]
        if offset in pointers and (pointers[offset] == '.text') != (value < start):
            raise ValueError('ARM pointer crosses storage classes')
        if value >= start:
            initialized_pointer(data, offset, value-start, size, data_refs, width=4)
        elif HEADER_SIZE <= value < len(code):
            initialized_pointer(data, offset, value, len(code), code_refs, width=4)
        else:
            raise ValueError('pointer outside module')
    name_offset = len(code)
    code += name.encode('ascii') + b'\0'
    code += bytes(-len(code) % 4)
    return pack_program(code, name_offset, ARM32_MODULE_SYNC, 65536 if module_type==0x101 else 0, data[bias:], size, code_refs, data_refs, data_offset=bias,
                        kind=module_type, attributes=0x8000 if module_type==0x101 else 0xa000)


if __name__ == '__main__':
    src, dst, kind = sys.argv[1:]
    Path(dst).write_bytes(package(Path(src).read_bytes(), Path(dst).stem, int(kind, 0)))
