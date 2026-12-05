"""Package ELF64/AArch64 code and private data using OS-9 idata/idref tables."""
import struct
from module_format import MODULE_SYNC, FORMAT_REVISION, seal

class ELF:
    def __init__(self, raw):
        self.raw=raw
        if raw[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',raw,18)[0]!=183: raise ValueError('expected little-endian ELF64')
        base=struct.unpack_from('<Q',raw,40)[0]
        stride,count,names=struct.unpack_from('<HHH',raw,58)
        self.sections=[struct.unpack_from('<IIQQQQIIQQ',raw,base+i*stride) for i in range(count)]
        strings=self.bytes(self.sections[names])
        self.names=[strings[s[0]:].split(b'\0',1)[0].decode() for s in self.sections]
        self.by_name=dict(zip(self.names,self.sections))
    def bytes(self, section): return self.raw[section[4]:section[4]+section[5]] if section[1]!=8 else b''
    def symbols(self, section):
        raw=self.bytes(section)
        return [struct.unpack_from('<IBBHQQ',raw,i) for i in range(0,len(raw),section[9])]
    def relocations(self):
        for sec in self.sections:
            if sec[1]!=4: continue
            syms=self.symbols(self.sections[sec[6]])
            for i in range(sec[4],sec[4]+sec[5],sec[9]):
                place,info,addend=struct.unpack_from('<QQq',self.raw,i)
                yield self.names[sec[7]],place,info&0xffffffff,syms[info>>32],addend

def reference_list(offsets):
    groups={}
    for offset in sorted(offsets): groups.setdefault(offset>>16,[]).append(offset&65535)
    out=bytearray()
    for high,lows in sorted(groups.items()):
        for first in range(0,len(lows),65535):
            part=lows[first:first+65535]
            out+=struct.pack('<HH',high,len(part))+struct.pack('<'+'H'*len(part),*part)
    return out+bytes(4)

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
    data_sec=elf.by_name['.data']; data_start=data_sec[3]
    data=bytearray(elf.bytes(data_sec))
    bss=elf.by_name.get('.bss')
    data_size=max(data_sec[3]+data_sec[5],bss[3]+bss[5] if bss else 0)-data_start
    if data_size>0x1000000: raise ValueError('private data exceeds 16 MiB')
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
            if kind!=257 or offset%8 or not 0<=offset<=len(data)-8:
                raise ValueError('initialized pointers require aligned ABS64 relocations')
            if target_section not in immutable|{'.data','.bss'}: raise ValueError('unsupported initialized pointer symbol')
            value=target-data_start if private else target
            limit=data_size if private else len(code)
            if not 0<=value<=limit: raise ValueError('initialized pointer target outside image/data')
            struct.pack_into('<Q',data,offset,value)
            (data_refs if private else code_refs).append(offset)
    idata=len(code)
    code+=struct.pack('<II',0,len(data))+data
    idref=len(code)
    code+=reference_list(code_refs)+reference_list(data_refs)
    code+=bytes((-(len(code)+4))%16+4)
    struct.pack_into('<HHI',code,0,MODULE_SYNC,FORMAT_REVISION,len(code))
    struct.pack_into('<I',code,12,name_offset)
    struct.pack_into('<HHHH',code,16,0x555,0x101,0x8000,1)
    struct.pack_into('<IIII',code,0x24,0x58,0,data_size,stack_size)
    struct.pack_into('<II',code,0x34,idata,idref)
    return seal(code)
