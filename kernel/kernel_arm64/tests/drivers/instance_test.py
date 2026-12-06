#!/usr/bin/env python3
"""Execute relocated EL1 driver instances and nested context gates on ARM64."""
from pathlib import Path
import os, struct, subprocess, sys, tempfile
here=Path(__file__).resolve().parents[2];sys.path.insert(0,str(here))
from shared_module import build_shared
from module_format import seal
cc=os.environ.get('Q9A_CC') or subprocess.check_output(['xcrun','--find','clang'],text=True).strip()
flags=['--target=aarch64-none-elf','-mcpu=cortex-a72','-O2','-ffreestanding','-fno-builtin','-fno-stack-protector',
       '-DQ9X_MODULE_SYNC=0xff79U','-mgeneral-regs-only','-mstrict-align','-ffixed-x28','-I'+str(here),'-I'+str(here.parent/'kernel_x86')]
with tempfile.TemporaryDirectory(prefix='q9-driver-') as temp:
    out=Path(temp)
    def compile(source,name,extra=()):
        obj=out/(name+'.o');subprocess.run([cc,*flags,*extra,'-c',str(source),'-o',str(obj)],check=True);return str(obj)
    name=out/'name.S';name.write_text('.section .rodata,"a"\n.global q9a_module_name\nq9a_module_name: .asciz "fixture"\n')
    objs=[compile(here/'drivers/entry.S','entry'),compile(here/'tests/drivers/fixture.c','fixture',['-fpie','-fvisibility=hidden','-fno-jump-tables']),compile(name,'name')]
    elf=out/'fixture.elf'
    subprocess.run(['ld.lld','-m','aarch64elf','--emit-relocs','--no-relax','-T',str(here/'programs/shared_program.ld'),'-o',str(elf),*objs],check=True)
    rows=subprocess.check_output(['llvm-nm','-n',str(elf)],text=True).splitlines()
    symbols={r.split()[2]:int(r.split()[0],16) for r in rows if len(r.split())==3}
    packet=bytearray(build_shared(elf.read_bytes(),symbols['q9a_module_name'],stack_size=0))
    struct.pack_into('<HH',packet,0x12,0xe01,0xa000)
    (out/'fixture.mod').write_bytes(seal(packet))
    start=out/'start.S';start.write_text('''
.section .text.start,"ax"
.global _start
_start:
    msr daifset,#15
    mrs x0,CurrentEL
    cmp x0,#8
    b.ne 1f
    mov x0,#0x80000000
    msr hcr_el2,x0
    adr x0,1f
    msr elr_el2,x0
    mov x0,#0x3c5
    msr spsr_el2,x0
    eret
1:  ldr x0,=stack_top
    mov sp,x0
    bl test
    mov x3,x0
    sub sp,sp,#16
    mov x2,#0x26
    movk x2,#2,lsl #16
    stp x2,x3,[sp]
    mov x0,#0x20
    mov x1,sp
    hlt #0xf000
    b .
.section .rodata,"a"
.balign 4096
.global fixture,fixture_end
fixture:
.incbin "'''+str(out/'fixture.mod')+'''"
fixture_end:
''')
    objs=[compile(start,'start'),compile(here/'tests/drivers/instance.c','instance'),
          compile(here.parent/'kernel_common/q9k_endian.c','endian'),
          compile(here.parent/'kernel_common/q9k_modcheck.c','modcheck'),
          compile(here.parent/'kernel_common/q9k_module.c','module'),
          compile(here.parent/'kernel_common/q9k_string.c','string',['-DQ9K_PROVIDE_LIBC_STRING'])]
    ld=out/'test.ld';ld.write_text('ENTRY(_start)\nSECTIONS { . = 0x40080000; .text : { *(.text.start) *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss*) } . += 0x10000; stack_top = .; }')
    subprocess.run(['ld.lld','-m','aarch64elf','-T',str(ld),'-o',str(out/'test.elf'),*objs],check=True)
    subprocess.run(['qemu-system-aarch64','-M','virt','-cpu','cortex-a72','-m','128M','-display','none','-serial','null','-monitor','none',
                    '-semihosting-config','enable=on,target=native','-kernel',str(out/'test.elf')],check=True,timeout=20)
print('Driver instances passed: private data, relocated code/data pointers, nested calls, x28 preservation, immutable code and profile rejection')
