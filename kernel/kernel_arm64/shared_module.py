"""Package ELF64/AArch64 code and private data using OS-9 idata/idref tables."""
import struct
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kernel_common.elf64 import ELF64, initialized_pointer, pack_program, private_area
from kernel_common.module_format import MODULE_SYNC


class ELF(ELF64):
    def __init__(self, raw):
        super().__init__(raw, 183)


def build_shared(raw, name_offset, stack_size=16384):
    elf=ELF(raw)
    immutable={'.image','.code'}
    code=bytearray(88)
    for label in ('.image','.code'):
        section=elf.by_name.get(label)
        if section is None: continue
        start=section[3]
        if start<len(code): raise ValueError('overlapping immutable sections')
        code+=bytes(start-len(code))+elf.bytes(section)
    for label,section in zip(elf.names,elf.sections):
        if section[2]&2 and section[5] and label not in immutable|{'.data','.bss'}: raise ValueError('unsupported allocated section '+label)
    data_start,data,data_size=private_area(elf)
    code_refs=[];data_refs=[]
    # Relocations allowed in immutable code. Data address ADRPs become x28-relative ADDs.
    pc_relative={260,261,273,274,275,277,278,279,280,282,283,284,285,286,299}
    low12={277,278,284,285,286,299}
    for section,place,kind,symbol,addend in elf.relocations():
        if section not in immutable|{'.data'}: continue
        target=symbol[4]+addend
        target_section=elf.names[symbol[3]] if symbol[3]<len(elf.names) else ''
        private=target_section in ('.data','.bss')
        if section in immutable:
            if kind in (311,312): raise ValueError('GOT code references are unsupported; compile all module objects with -fvisibility=hidden and mark external data/address-taken function declarations hidden')
            if kind not in pc_relative: raise ValueError(f'unsupported code relocation {kind}')
            if not private: continue
            offset=target-data_start
            if not 0<=offset<=data_size: raise ValueError('data reference outside private area')
            if kind==275:
                instruction=struct.unpack_from('<I',code,place)[0]
                if instruction&0x9f000000!=0x90000000 or instruction&31==31: raise ValueError('expected ADRP')
                # ADD Xd,X28,#page,LSL #12. Data base is page aligned at fork.
                struct.pack_into('<I',code,place,0x91400000|((offset>>12)<<10)|(28<<5)|(instruction&31))
            elif kind not in low12: raise ValueError(f'unsupported PC-relative private-data relocation {kind}')
        else:
            offset=place-data_start
            if kind!=257:
                raise ValueError('initialized pointers require aligned ABS64 relocations')
            if target_section not in immutable|{'.data','.bss'}: raise ValueError('unsupported initialized pointer symbol')
            value=target-data_start if private else target
            limit=data_size if private else len(code)
            initialized_pointer(data, offset, value, limit, data_refs if private else code_refs)
    return pack_program(code, name_offset, MODULE_SYNC, stack_size, data, data_size,
                        code_refs, data_refs)
