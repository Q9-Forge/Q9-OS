#!/usr/bin/env python3
"""Package the linked kernel as a Q9 system module, preserving ELF for debugging."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from module_format import seal, FORMAT_REVISION, MODULE_SYNC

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
assert base == 0x40200000 and len(image) >= 0x58
assert base + len(image) == symbols['__bss_start'], 'file/BSS boundary must match the module header'
image[:0x58] = bytes(0x58)
struct.pack_into('<HHI', image, 0, MODULE_SYNC, FORMAT_REVISION, len(image))
struct.pack_into('<I', image, 0xc, symbols['q9a_kernel_name'] - base)
struct.pack_into('<HHHH', image, 0x10, 0x555, 0x0c01, 0xa000, 1)
struct.pack_into('<I', image, 0x24, symbols['_start'] - base)
struct.pack_into('<I', image, 0x2c, symbols['__bss_end'] - symbols['__bss_start'])
struct.pack_into('<I', image, 0x30, 0x10000)
image = seal(image)
(out/'kernel.mod').write_bytes(image)
(out/'kernel_payload.S').write_text(f'''.section .rodata.kernel, "a"
.balign 16
.global q9boot_kernel_profile
q9boot_kernel_profile:
.quad 0xa646, {base:#x}
.global q9boot_kernel, q9boot_kernel_end
q9boot_kernel:
.incbin "{out/'kernel.mod'}"
q9boot_kernel_end:
''')
print(f'Packaged kernel.mod: {len(image)} bytes, system/object, load {base:#x}')
