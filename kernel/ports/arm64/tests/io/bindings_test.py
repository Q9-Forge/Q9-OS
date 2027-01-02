#!/usr/bin/env python3
"""Execute driver-owned console bindings through IOMan, including context restoration."""
from pathlib import Path
import os, subprocess, sys, tempfile
import json
here=Path(__file__).resolve().parents[2]
build=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else here/'build/io-separated'
cc=os.environ.get('Q9A_CC') or subprocess.check_output(['xcrun','--find','clang'],text=True).strip()
flags=['--target=aarch64-none-elf','-mcpu=cortex-a72','-O2','-ffreestanding','-fno-builtin','-fno-stack-protector',
       '-DQ9X_MODULE_SYNC=0xff79U','-mgeneral-regs-only','-mstrict-align','-ffixed-x28','-I'+str(here),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-I'+str(here.parents[2]/'include')]
with tempfile.TemporaryDirectory(prefix='q9-console-native-') as tmp:
    out=Path(tmp)
    sys.path.insert(0, str(Path(__file__).resolve().parents[5] / 'tools'))
    from q9build.device_descriptor import build_descriptor
    config=json.loads((here/'pi400/native/term.json').read_text())
    config.pop('window')
    config['name']='ttyx';config['port']=0
    for role,name in [('input','inputx'),('output','outputx'),('mirror','mirrorx'),('control','servicex')]:
        config['bindings'][role]['module']=name
    (out/'descriptor.mod').write_bytes(build_descriptor(config))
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
        ('descriptor_module','descriptor_end',out/'descriptor.mod'),
        ('scf_module','scf_end',build/'modules/scf.mod'),
        ('pipe_module','pipe_end',build/'modules/pipe.mod'),('pipeman_module','pipeman_end',build/'modules/pipeman.mod'),('mux_module','mux_end',build/'modules/scpicns.mod'),
        ('control_module','control_end',build/'modules/maintpi.mod'),
        *[(n+'_module',n+'_end',build/'modules'/(n+'.mod')) for n in ('winman','term','t0','w',*(f'w{i}' for i in range(2,8)))]]))
    objs=[compile(start,'start'),compile(here/'tests/io/bindings_test.c','test'),
        compile(here.parents[2]/'ioman/native/ioman.c','ioman',['-Dmemcpy=q9_io_copy','-Dmemset=q9_io_set']),
        compile(here.parents[2]/'ioman/core/q9ioman.c','core'),
        compile(here.parents[1]/'core/q9k_module.c','module'),compile(here.parents[1]/'core/q9k_string.c','string')]
    ld=out/'test.ld';ld.write_text('ENTRY(_start)\nSECTIONS { . = 0x40080000; .text : { *(.text.start) *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss*) } . = ALIGN(16); . += 0x10000; stack_top = .; }')
    subprocess.run(['ld.lld','-m','aarch64elf','-T',str(ld),'-o',str(out/'test.elf'),*objs],check=True)
    subprocess.run(['qemu-system-aarch64','-M','virt','-cpu','cortex-a72','-m','128M','-display','none','-serial','null','-monitor','none',
        '-semihosting-config','enable=on,target=native','-kernel',str(out/'test.elf')],check=True,timeout=30)
print('PASS native console and pipe attachment rollback, busy detach, and reattach')
print('Packaged winman, wildcard allocation, device reports, inheritance, SCF options, DWEnd, focus, serial and x28 checks passed')
