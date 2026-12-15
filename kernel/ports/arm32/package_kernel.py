"""Build the kernel-first ARM32 boot stream from the linked system and PIC modules."""
from pathlib import Path
import subprocess
import sys
from q9build.module_format import ARM32_MODULE_SYNC, fixed_kernel

out = Path(sys.argv[1])
rows = subprocess.check_output([sys.argv[2], '-n', out/'system.elf'], text=True).splitlines()
symbols = {r[2]: int(r[0],16) for r in map(str.split,rows) if len(r)==3}
module = out/'kernel.mod'
image = bytearray(module.read_bytes())
base = symbols['q9a_kernel_module']
if base != 0x100000 or len(image) != symbols['__data_load']-base + symbols['__data_end']-symbols['__data_start']+4:
    raise ValueError('invalid ARM32 kernel load layout')
kernel = fixed_kernel(image, symbols, ARM32_MODULE_SYNC,
                      state_base=symbols["__data_start"], stack_base=symbols["__bss_end"])
module.write_bytes(kernel)
stream = kernel + (out/'bootmods').read_bytes() + (out/'startup.mods').read_bytes()
if len(stream)>0x100000:
    raise ValueError('ARM32 bootfile exceeds reserved memory')
(out/'q9boot').write_bytes(stream)
