#!/usr/bin/env python3
"""Seal the fixed-address RV64 kernel ELF as a Q9 system module."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys

here = Path(__file__).resolve().parent
repo = here.parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.module_format import FORMAT_REVISION, RISCV_MODULE_SYNC, seal

out = Path(sys.argv[1]).resolve()
elf = out / "kernel.elf"
def tool(variable, name):
    """Tool from the environment (as build_modules.py), else the GNU or the Homebrew name."""
    return (os.environ.get(variable) or shutil.which("riscv64-unknown-elf-" + name)
            or shutil.which("riscv64-elf-" + name))


objcopy = tool("Q9R_OBJCOPY", "objcopy")
nm = tool("Q9R_NM", "nm")
if not objcopy or not nm:
    raise SystemExit("RV64 kernel packaging needs objcopy and nm (Q9R_OBJCOPY, Q9R_NM)")
rows = subprocess.check_output([nm, "-n", str(elf)], text=True).splitlines()
symbols = {row.split()[2]: int(row.split()[0], 16)
           for row in rows if len(row.split()) == 3}
base = symbols["q9a_kernel_module"]
if base != 0x80300000 or symbols["q9a_kernel_entry"] != base + 0x800:
    raise SystemExit("RV64 kernel base or module entry moved")
module_path = out / "kernel.mod"
subprocess.run([objcopy, "-O", "binary", str(elf), str(module_path)], check=True)
image = bytearray(module_path.read_bytes())
if len(image) != symbols["__bss_start"] - base or len(image) < 0x800:
    raise SystemExit("RV64 kernel file/BSS boundary mismatch")
image[:0x58] = bytes(0x58)
struct.pack_into("<HHI", image, 0, RISCV_MODULE_SYNC, FORMAT_REVISION, len(image))
struct.pack_into("<I", image, 0x0c, symbols["q9a_kernel_name"] - base)
struct.pack_into("<HHHH", image, 0x10, 0x555, 0x0c01, 0xa000, 1)
struct.pack_into("<I", image, 0x24, symbols["q9a_kernel_entry"] - base)
struct.pack_into("<I", image, 0x2c, symbols["__bss_end"] - symbols["__bss_start"])
struct.pack_into("<I", image, 0x30, symbols["__stack_top"] - symbols["__data_end"])
image = seal(image)
module_path.write_bytes(image)
print(f"Packaged RV64 kernel.mod: {len(image)} bytes")
