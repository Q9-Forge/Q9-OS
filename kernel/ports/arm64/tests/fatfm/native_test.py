#!/usr/bin/env python3
"""Execute packaged FAT32 module through IOMan, including context restoration."""
from pathlib import Path
import os, subprocess, sys, tempfile, struct
from manager_test import disk_image
here=Path(__file__).resolve().parents[2]
build=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else here/'build/fatfm'
cc=os.environ.get('Q9A_CC') or subprocess.check_output(['xcrun','--find','clang'],text=True).strip()
flags=['--target=aarch64-none-elf','-mcpu=cortex-a72','-O2','-ffreestanding','-fno-builtin','-fno-stack-protector',
       '-DQ9X_MODULE_SYNC=0xff79U','-mgeneral-regs-only','-mstrict-align','-ffixed-x28','-I'+str(here),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-I'+str(here.parents[2]/'include')]
with tempfile.TemporaryDirectory(prefix='q9-fat-native-') as tmp:
    out=Path(tmp)
    image=disk_image()
    first,total=struct.unpack_from('<II',image,446+8)
    second=first+total
    struct.pack_into('<B3sB3sII',image,462,0,bytes(3),12,bytes(3),second,total)
    image[second*512:]=image[first*512:second*512]
    for sector in (second,second+6):
        struct.pack_into('<I',image,sector*512+28,second)
    (out/'disk.img').write_bytes(image)
    sys.path.insert(0,str(here.parents[2]/'tools'))
    from q9build.device_descriptor import build_block_descriptor
    for name,partition in [('alias',1),('second',2)]:
        (out/name).write_bytes(build_block_descriptor(dict(name=name,manager='fatfm',
                                                           driver='sdpi',partition=partition,mode=3)))
    def compile(source,name,extra=()):
        obj=out/(name+'.o');subprocess.run([cc,*flags,*extra,'-c',str(source),'-o',str(obj)],check=True);return str(obj)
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
.section .data,"aw"
'''+''.join('.balign 4096\n.global '+name+','+end+'\n'+name+':\n.incbin "'+str(file)+'"\n'+end+':\n' for name,end,file in [
        ('fat_module','fat_end',build/'modules/fatfm.mod'),('dd_module','dd_end',build/'modules/sd0.mod'),('alias','alias_end',out/'alias'),('second','second_end',out/'second'),('disk_image','disk_end',out/'disk.img')]))
    objs=[compile(start,'start'),compile(here/'tests/fatfm/native_test.c','test'),
        compile(here.parents[2]/'ioman/native/ioman.c','ioman',['-Dmemcpy=q9_io_copy','-Dmemset=q9_io_set']),
        compile(here.parents[2]/'ioman/core/q9ioman.c','core'),
        compile(here.parents[1]/'core/q9k_module.c','module'),compile(here.parents[1]/'core/q9k_string.c','string')]
    ld=out/'test.ld';ld.write_text('ENTRY(_start)\nSECTIONS { . = 0x40080000; .text : { *(.text.start) *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss*) } . += 0x10000; stack_top = .; }')
    subprocess.run(['ld.lld','-m','aarch64elf','-T',str(ld),'-o',str(out/'test.elf'),*objs],check=True)
    subprocess.run(['qemu-system-aarch64','-M','virt','-cpu','cortex-a72','-m','256M','-display','none','-serial','null','-monitor','none',
        '-semihosting-config','enable=on,target=native','-kernel',str(out/'test.elf')],check=True,timeout=30)
print('Native FAT32 module: two volumes, alias, failed START rollback, IOMan mount/create/read/write/seek/metadata/dup/chdir/rename/delete and x28 preservation passed')
