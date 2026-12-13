#!/usr/bin/env python3
"""Run the real relocated handoff on QEMU Pi 4; no USB emulation required."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
here = Path(__file__).resolve().parent
cc = os.environ.get('Q9A_CC') or subprocess.check_output(['xcrun','--find','clang'],text=True).strip()
def run(tmp,cached):
    out = Path(tmp)
    sources=[('test',here/'update_jump_test.S'),('jump',here.parents[2]/'pi400/native/update_jump.S')]
    flags=['-ffreestanding','-O2','-mgeneral-regs-only','-DQ9A_BOARD_PI400','-DQ9A_IDENTITY_MMU','-DTEST_MMU'] if cached else []
    if cached: sources.append(('map',here/'pi_mmu_test.c'))
    for name, source in sources:
        subprocess.run([cc,'--target=aarch64-none-elf','-mcpu=cortex-a72',*flags,'-c',str(source),'-o',str(out/(name+'.o'))],check=True)
    (out/'layout.ld').write_text('ENTRY(_test)\nSECTIONS { . = 0x80000; .text : { *(.text.boot) *(.text*) } . = 0x800000; .payload : { *(.payload) } }\n')
    subprocess.run(['ld.lld','-m','aarch64elf','-T',str(out/'layout.ld'),'-o',str(out/'test.elf'),*[str(out/(n+'.o')) for n,_ in sources]],check=True)
    subprocess.run(['qemu-system-aarch64','-M','raspi4b','-display','none','-serial','null','-monitor','none',
                    '-semihosting-config','enable=on,target=native','-device',f'loader,file={out}/test.elf,cpu-num=0'],check=True,timeout=20)
for cached in (False,True):
    with tempfile.TemporaryDirectory(prefix='q9-jump-') as tmp:
        run(tmp,cached)
print('Pi 400 cache and permissions probes passed, cold and cached restart paths verified')
print('ARM64 RAM handoff passed: relocated trampoline, byte-exact overwrite, entry address, EL1 and preserved DTB argument')
