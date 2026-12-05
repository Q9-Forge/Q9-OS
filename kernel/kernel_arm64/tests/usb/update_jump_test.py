#!/usr/bin/env python3
"""Run the real relocated handoff on QEMU Pi 4; no USB emulation required."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
here = Path(__file__).resolve().parent
cc = os.environ.get('Q9A_CC') or subprocess.check_output(['xcrun','--find','clang'],text=True).strip()
with tempfile.TemporaryDirectory(prefix='q9-jump-') as tmp:
    out = Path(tmp)
    for name, source in [('test',here/'update_jump_test.S'),('jump',here.parents[1]/'pi400/native/update_jump.S')]:
        subprocess.run([cc,'--target=aarch64-none-elf','-mcpu=cortex-a72','-c',str(source),'-o',str(out/(name+'.o'))],check=True)
    (out/'layout.ld').write_text('ENTRY(_test)\nSECTIONS { . = 0x80000; .text : { *(.text.boot) *(.text*) } . = 0x800000; .payload : { *(.payload) } }\n')
    subprocess.run(['ld.lld','-m','aarch64elf','-T',str(out/'layout.ld'),'-o',str(out/'test.elf'),str(out/'test.o'),str(out/'jump.o')],check=True)
    subprocess.run(['qemu-system-aarch64','-M','raspi4b','-display','none','-serial','null','-monitor','none',
                    '-semihosting-config','enable=on,target=native','-device',f'loader,file={out}/test.elf,cpu-num=0'],check=True,timeout=20)
print('ARM64 RAM handoff passed: relocated trampoline, byte-exact overwrite, entry address, EL1 and preserved DTB argument')
