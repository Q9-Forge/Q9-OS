#!/usr/bin/env python3
"""Compile the existing Q9 C kernel for Xtensa; target glue is kept here."""
import os, subprocess
from pathlib import Path
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
OUT=HERE/'build'
OUT.mkdir(exist_ok=True)
CC=os.environ.get('Q9E_CC','xtensa-esp32-elf-gcc')
from flash_layout import RADIO, FLAGS as FLASH_FLAGS
FLAGS=FLASH_FLAGS+['-DQ9X_CFG_KSTACK_SIZE=10240U','-DQ9X_MODULE_SYNC=0x5854','-DQ9_ARCH_XTENSA','-DQ9X_CFG_QUIET_BOOT=1U','-DQ9X_CFG_VALIDATE_NATIVE_ADDRESS=1U','-DQ9X_CFG_NPROC=8U','-DQ9X_CFG_NMODULES=32U','-DQ9X_SIG_QUEUE_MAX=32U','-DQ9X_FRAME_WORDS=32U','-DQ9X_PROC_MEMBLOCKS=32U','-std=c11','-Os','-g','-mabi=call0','-mtext-section-literals','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-common','-ffunction-sections','-fdata-sections','-Wall','-Wextra','-Werror','-I'+str(HERE),'-I'+str(ROOT/'kernel/core'),'-I'+str(ROOT/'kernel/paramblock'),'-I'+str(ROOT/'include')]
GROUPS=[ROOT/'kernel/core',ROOT/'kernel/paramblock']
def run(args): subprocess.run(list(map(str,args)),check=True)
def compile(source,name):
 out=OUT/(name+'.o');run([CC,*FLAGS,'-c',source,'-o',out]);return out
if __name__=='__main__':
 objects=[compile(group/(name+'.c'),name) for group in GROUPS for name in (group/'sources.txt').read_text().split()]
 objects += [compile(HERE/'native_load.c','native_load'),compile(HERE/'platform.c','platform'),compile(HERE/'cpu.c','cpu'),compile(HERE/'flash.c','flash'),compile(HERE/'selftest.c','selftest'),compile(HERE/'kernel_header.S','kernel_header'),compile(HERE/'entry.S','entry')]
 run([CC,*[f for f in FLAGS if f!='-mabi=call0'],'-mabi=windowed',*(['-mlongcalls'] if RADIO else []),'-c',HERE/'boot.c','-o',OUT/'boot.o'])
 objects.append(OUT/'boot.o')
 run([CC,'-mabi=call0','-nostdlib','-Wl,--gc-sections','-Wl,-Map,'+str(OUT/'kernel.map'),*(['-Wl,--defsym=radio_core=1'] if RADIO else []),'-T',HERE/'kernel.ld',*objects,'-o',OUT/'kernel.elf'])
