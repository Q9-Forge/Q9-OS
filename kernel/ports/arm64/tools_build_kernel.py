#!/usr/bin/env python3
"""Package the linked kernel as a Q9 system module, preserving ELF for debugging."""
from pathlib import Path
import shutil
import os
import struct
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.module_format import seal, FORMAT_REVISION, MODULE_SYNC
from shared_module import ELF

out = Path(sys.argv[1]).resolve()
(out/'q9kernel.mod').unlink(missing_ok=True) # remove the former generated artifact
elf = out/'q9arm64.elf'
rows = subprocess.check_output(['llvm-nm', '-n', str(elf)], text=True).splitlines()
symbols = {r.split()[2]: int(r.split()[0], 16) for r in rows if len(r.split()) == 3}
base = symbols['q9a_kernel_module']
objcopy = shutil.which('llvm-objcopy')
if not objcopy:
    raise SystemExit('kernel packaging needs llvm-objcopy')
subprocess.run([objcopy, '-O', 'binary', str(elf), str(out/'kernel.mod')], check=True)
image = bytearray((out/'kernel.mod').read_bytes())
assert base == 0 and len(image) >= 0x800
assert base + len(image) == symbols['__bss_start'], 'file/BSS boundary must match the module header'
image[:0x58] = bytes(0x58)
struct.pack_into('<HHI', image, 0, MODULE_SYNC, FORMAT_REVISION, len(image))
struct.pack_into('<I', image, 0xc, symbols['q9a_kernel_name'] - base)
struct.pack_into('<HHHH', image, 0x10, 0x555, 0x0c01, 0xa000, 1)
struct.pack_into('<I', image, 0x24, symbols['_start'] - base)
struct.pack_into('<I', image, 0x2c, symbols['__bss_end'] - symbols['__bss_start'])
struct.pack_into('<I', image, 0x30, 0x10000)
# Absolute fixups are permitted only in the initialized data load image.
# Every code reference must remain invariant under a page-aligned relocation.
elf_image=ELF(elf.read_bytes())
allowed={260,261,273,274,275,277,278,279,280,282,283,284,285,286,311,312}
references=[]
for section,place,kind,symbol,addend in elf_image.relocations():
    if section.startswith('.debug'): continue
    if kind==257 and section=='.data':
        offset=place-symbols['__data_start']
        if offset%8 or not 0<=offset<=symbols['__data_end']-symbols['__data_start']-8:
            raise ValueError('unbounded initialized pointer')
        references.append(offset)
    elif kind not in allowed:
        raise ValueError(f'kernel is not position independent: {section} relocation {kind}')
references.extend(range(symbols['__got_start']-symbols['__data_start'],symbols['__got_end']-symbols['__data_start'],8))
references=sorted(set(references))
if 16+4*len(references)>0x800-0x58: raise ValueError('kernel relocation profile exceeds entry padding')
struct.pack_into('<QII',image,0x58,0x315049434b394151,len(references),0)
for i,offset in enumerate(references):
    value=struct.unpack_from('<Q',image,symbols['__data_load']+offset)[0]
    if value>symbols['__stack_top']: raise ValueError('initialized pointer outside kernel image/state')
    struct.pack_into('<I',image,0x68+4*i,offset)
image = seal(image)
(out/'kernel.mod').write_bytes(image)
(out/'kernel_payload.S').write_text(f'''.section .rodata.kernel, "a"
.balign 16
.global q9boot_kernel_profile
q9boot_kernel_profile:
.quad 0xa647, {base:#x}
.global q9boot_kernel, q9boot_kernel_end
q9boot_kernel:
.incbin "{out/'kernel.mod'}"
q9boot_kernel_end:
''')
print(f'Packaged kernel.mod: {len(image)} bytes, system/object, page-relocatable')
