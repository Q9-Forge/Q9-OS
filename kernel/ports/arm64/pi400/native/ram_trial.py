#!/usr/bin/env python3
"""Make a temporary Pi 400 RAM update from an SD build, without writing SD.

Substitute a memory-backed q9_boot_sd at link time. The raw stream lives
in the module pool only until copied into the standard staging area. Q9
then validates and installs modules normally. The file system stays on SD.
"""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile
import sys
from update_tool import package

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('build', type=Path)
build = parser.parse_args().build.resolve()
raw = (build/'q9boot').read_bytes()
if not 0x804 <= len(raw) <= 0x80000:
    raise SystemExit('Trial needs a q9boot stream between 0x804 and 0x80000 bytes')
cc = os.environ.get('Q9A_CC') or (subprocess.check_output(
    ['xcrun','--find','clang'],text=True).strip() if sys.platform=='darwin' else 'clang')
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    adapter = out/'trial.c'
    adapter.write_text('''
#include "boot_info.h"
extern void q9_pi_video_put(unsigned char);
extern const unsigned char trial_begin[],trial_end[];
const char *q9_boot_sd(struct q9a_boot_info *info,void *destination,size_t capacity)
{
    size_t n = (uintptr_t)trial_end - (uintptr_t)trial_begin;
    if (n > capacity) return "Trial stream exceeds staging area";
    for (size_t i=0;i<n;++i) ((unsigned char *)destination)[i]=trial_begin[i];
    *info=(struct q9a_boot_info){Q9A_BOOT_FILE_MAGIC,n,destination,q9_pi_video_put};
    return 0;
}
''')
    stream = out/'trial.S'
    stream.write_text('.section .trial,"a"\n.global trial_begin,trial_end\n'
                      f'trial_begin:\n.incbin "{build}/q9boot"\ntrial_end:\n')
    layout = out/'trial.ld'
    layout.write_text((build/'boot-sd.ld').read_text().replace(
        '/DISCARD/', '.trial 0x100000 : { KEEP(*(.trial)) }\n    /DISCARD/'))
    objects = [build/(name+'.o') for name in (
        'boot_entry','boot_loader','q9k_string','boot_environment','boot_identity_mmu',
        'pinative_memory','pinative_firmware','boot_pi_video','boot_pi_framebuffer')]
    for source in [adapter, stream]:
        obj = out/(source.name+'.o')
        subprocess.run([cc,'--target=aarch64-none-elf','-mcpu=cortex-a72','-O2',
                        '-ffreestanding','-mgeneral-regs-only','-mstrict-align',
                        '-I'+str(here.parents[3]/'native'),'-c',source,'-o',obj],check=True)
        objects.append(obj)
    subprocess.run([os.getenv('Q9A_LD','ld.lld'),'-m','aarch64elf','-T',layout,
                    '--build-id=none','-o',out/'trial.elf',*objects],check=True)
    subprocess.run(['llvm-objcopy','-O','binary',out/'trial.elf',out/'trial.img'],check=True)
    image = (out/'trial.img').read_bytes()
    if image[0x80000:] != raw:
        raise SystemExit('Trial image does not match the SD module stream')
    packet = build/'ram-trial.q9u'
    packet.write_bytes(package(image))
    print(f'Created {packet} ({len(image)} bytes of RAM image)')
