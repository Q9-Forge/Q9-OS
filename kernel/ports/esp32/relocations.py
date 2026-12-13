"""Extract explicit absolute-pointer fixups from a linked Xtensa ELF32 image.

PC-relative instructions remain valid when the whole text section moves. Reject
any instruction relocation outside text and any unknown allocated relocation;
never infer pointers by scanning words that happen to resemble addresses.
"""
import struct

def relocation_table(path):
    elf = path.read_bytes()
    if elf[:6] != b'\x7fELF\x01\x01':
        raise ValueError('expected little-endian ELF32')
    shoff = struct.unpack_from('<I', elf, 32)[0]
    entsize, count, names = struct.unpack_from('<HHH', elf, 46)
    sections = [struct.unpack_from('<10I', elf, shoff + i * entsize) for i in range(count)]
    strings = elf[sections[names][4]:sections[names][4] + sections[names][5]]
    def name(s): return strings[s[0]:].split(b'\0', 1)[0].decode()
    text = next(s for s in sections if name(s) == '.text')
    ro = next(s for s in sections if name(s) == '.rodata')
    fixes = {}
    for section in sections:
        if section[1] != 4: continue  # SHT_RELA
        target = sections[section[7]]
        if not target[2] & 2: continue  # SHF_ALLOC
        if target not in (text, ro): raise ValueError('unexpected allocated relocation section')
        symtab = sections[section[6]]
        for at in range(section[4], section[4] + section[5], 12):
            address, info, addend = struct.unpack_from('<IIi', elf, at)
            kind, symbol = info & 255, info >> 8
            _, value, _, _, _, index = struct.unpack_from('<IIIBBH', elf, symtab[4] + symbol * 16)
            if kind in (0, 6, 8, 11, 12): continue  # NONE, assembler/linker relaxation metadata
            if kind in range(20, 35):  # SLOTn_OP: call/jump/l32r within the same text
                if target != text or index != sections.index(text):
                    raise ValueError('instruction references outside text')
                continue
            if kind != 1: raise ValueError(f'unsupported Xtensa relocation {kind}')
            if index == 0xfff1: continue  # absolute linker constants (e.g. entry offset)
            location = address - target[3] + (text[5] if target == ro else 0)
            resolved = struct.unpack_from('<I', elf, target[4] + address - target[3])[0]
            if index == sections.index(text):
                relative = resolved - text[3]
                limit, tag = text[5], 0x80000000
            elif index == sections.index(ro):
                relative = resolved - ro[3]
                limit, tag = ro[5], 0
            else: raise ValueError('absolute pointer references unsupported section')
            if relative < 0 or relative >= limit or location & 3:
                raise ValueError(f'out-of-range or unaligned pointer relocation: {location:x} -> {relative:x} limit {limit:x}')
            if location in fixes: raise ValueError('duplicate relocation')
            fixes[location] = tag | relative
    return text[5], text[5] + ro[5], b''.join(struct.pack('<II', a, b) for a, b in sorted(fixes.items()))
