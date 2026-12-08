"""Build native Q9 resident modules from repository C sources, not substitutes."""
import os,subprocess
from seal import seal_crc
from pathlib import Path
from build import ROOT,HERE,OUT,CC,FLAGS,run
TOOLS=Path(os.environ.get('Q9_TOOLS_ROOT', ROOT.parent/'Q9-Tools')).resolve()
if not (TOOLS/'ports/esp32/runtime.c').is_file():
 raise SystemExit(f'Q9-Tools ESP32 runtime missing: {TOOLS}; set Q9_TOOLS_ROOT')
MODS=OUT/'modules'
MODS.mkdir(exist_ok=True)
for old in MODS.glob("*.bin"):
 old.unlink()
PREFIX=CC.removesuffix('gcc')
K=ROOT/'kernel/kernel_x86'
run([os.environ.get('HOSTCC','cc'),'-std=c11','-DQ9X_HOSTED','-DQ9X_MODULE_SYNC=0x5854','-I'+str(K),K/'q9x86_modfix.c',K/'q9x86_module.c','-o',OUT/'modfix'])
index=4

def build(name,sources,kind=1,data=256,stack=4096,extra=(),config=False):
 global index
 offset=index*0x10000;index+=1;base=0x400d0000+offset;dbase=0x3f400000+offset
 work=OUT/name;work.mkdir(exist_ok=True)
 flags=FLAGS+['-fno-jump-tables',*extra]
 canonical='-D__Q9_XTENSA__' in extra
 objects=[]
 if not config:
  h=work/'header.S'
  h.write_text(f''' .section .head,"a"
.global mod_start
mod_start:
.short 0x5854,2
.long 0,0,88
.short 0x555,{kind*256+1},{0x8000 if kind==1 else 0xa000},1
.long 0,0,0,__entry_offset,0,{data},{stack},0,0,0,0,0,{dbase}
.short 0
.long 0,0
.short 0
.asciz "{name}"
.balign 4
''')
  sources=[h,*sources]
 for num,src in enumerate(sources):
  obj=work/f'{num}.o'
  source_flags=flags.copy()
  if canonical and Path(src).name=='q9rt_x86.c':
   source_flags += ['-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset']
  run([CC,*source_flags,'-c',src,'-o',obj]);objects.append(obj)
 script=work/'module.ld'
 script.write_text(f'''ENTRY(mod_entry)
SECTIONS {{
 .text {base:#x} : AT(0) {{ KEEP(*(.head)) *(.literal* .text*) . = ALIGN(4); }}
 .rodata ({dbase:#x} + SIZEOF(.text)) : AT(SIZEOF(.text)) {{ *(.rodata*) . = ALIGN(4); }}
 .forbidden (NOLOAD) : {{ *(.data* .bss* .sdata* .sbss* COMMON) }}
 ASSERT(SIZEOF(.forbidden)==0,"modules must use their per-instance state")
 ASSERT(SIZEOF(.text)+SIZEOF(.rodata)<65536,"module exceeds resident slot")
 __entry_offset = mod_entry - {base:#x};
 /DISCARD/ : {{ *(.eh_frame .comment .note.*) }}
 .xtensa.info 0 : {{ *(.xtensa.info) }}
 .xt.prop 0 : {{ *(.xt.prop*) }}
 .xt.lit 0 : {{ *(.xt.lit*) }}
}}
''')
 elf=work/(name+'.elf')
 run([CC,'-mabi=call0','-nostdlib','-Wl,--gc-sections','-T',script,*objects,'-o',elf])
 image=MODS/f'{offset:06x}-{name}.bin'
 run([PREFIX+'objcopy','-O','binary','--only-section=.text','--only-section=.rodata',elf,image])
 # Reserve a padded CRC trailer before fixing size and header parity.
 image.write_bytes(image.read_bytes()+b'\0'*4)
 run([OUT/'modfix',image])
 seal_crc(image)

cfg=['-I'+str(K/'tests/modules')]
build('init',[ROOT/'tools/image/x86/init.S'],config=True,extra=cfg+['-DQ9_INIT_CPU=0x5854','-DQ9_INIT_PROCS=8','-DQ9_INIT_NAME="Q9-OS ESP32"','-DQ9_INIT_REV="Q9-OS/Xtensa"'])
build('term',[ROOT/'tools/image/x86/desc_term.S'],config=True,extra=cfg+['-DQ9_TERM_PORT=0x3ff40000','-DQ9_TERM_DRIVER="scesp32"'])
build('ioman',[ROOT/'ioman/ioman_esp32/entry.S',ROOT/'ioman/ioman_esp32/calls.c',*[ROOT/'ioman/ioman_x86'/f'{n}.c' for n in ['q9ioman_x86','q9ioman_x86_dev','q9ioman_x86_alias']]],kind=12,data=1024,extra=['-I'+str(ROOT/'ioman/ioman_x86')])
build('scf',[ROOT/'manager/scf/scf_esp32/entry.c',ROOT/'manager/scf/scf_x86/q9scf_x86.c'],kind=13,data=128,extra=['-I'+str(ROOT/'manager/scf/scf_x86')])
build('scesp32',[ROOT/'driver/scf/scesp32/scesp32.c'],kind=14,data=32)
build('n0',[ROOT/'tools/image/x86/desc_n0.S'],config=True,extra=cfg)
build('null',[ROOT/'driver/scf/null/null_esp32/entry.c',ROOT/'driver/scf/null/null_x86/q9null_x86.c'],kind=14,data=32)
build('pipe',[ROOT/'tools/image/x86/desc_pipe.S'],config=True,extra=cfg)
build('pipeman',[ROOT/'manager/pipe/pipe_esp32/entry.c',ROOT/'manager/pipe/pipe_x86/q9pipe_x86.c'],kind=13,data=256,extra=['-I'+str(ROOT/'manager/pipe/pipe_x86')])
build('dd',[ROOT/'tools/image/x86/desc_dd.S'],config=True,extra=cfg+['-DQ9_DD_PORT=0x3f400000','-DQ9_DD_DRIVER="ramflash"'])
build('rbf',[ROOT/'manager/rbf/rbf_esp32/entry.c',ROOT/'manager/rbf/rbf_x86/q9rbf_x86.c'],kind=13,data=128,extra=['-I'+str(ROOT/'manager/rbf/rbf_x86')])
build('ramflash',[ROOT/'driver/rbf/ramflash_esp32/ramflash.c'],kind=14,data=32)
# Q9-OS supplies boot/session programs; user utilities come from Q9-Tools.
for name,data,stack in [('sysgo',256,8192),('q9sh',4096,8192),('login',256,8192),('tsmon',256,8192)]:
 build(name,[ROOT/'cmds/esp32/entry.S',ROOT/'cmds/x86/q9rt_x86.c',ROOT/f'cmds/x86/{name}_x86.c'],data=data,stack=stack,extra=['-I'+str(ROOT/'cmds/x86'),'-DQ9_PLATFORM_NAME="ESP32"','-DQ9_SYSTEM_BANNER="Q9-OS/ESP32 system starting..."'])
# Disk commands execute directly from aligned RBF extents.
index=0x23
for name in ['echo','mdir','mfree','procs','date','tmode','dir','list','copy','del','makdir','ident','sleep']:
 build(name,[ROOT/'cmds/esp32/tools_entry.S',ROOT/'cmds/x86/q9rt_x86.c',TOOLS/'ports/esp32/start.c',TOOLS/'ports/esp32/runtime.c',TOOLS/'ports/esp32/arithmetic.c',TOOLS/f'SYSTEM/{name}/{name}.c'],data=18700 if name=='dir' else 256,stack=8192,extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(TOOLS/'ports/esp32/include'),'-I'+str(TOOLS/'ports/arm64/include'),'-I'+str(ROOT/'kernel/kernel_arm64'),'-I'+str(ROOT/'cmds/x86'),f'-DQ9E_TOOL_NAME="{name}"'])
build('porttest',[ROOT/'cmds/esp32/entry.S',ROOT/'cmds/x86/q9rt_x86.c',HERE/'tests/porttest.c'],extra=['-I'+str(ROOT/'cmds/x86')])

build('runtimecheck',[ROOT/'cmds/esp32/tools_entry.S',ROOT/'cmds/x86/q9rt_x86.c',TOOLS/'ports/esp32/start.c',TOOLS/'ports/esp32/runtime.c',TOOLS/'ports/esp32/arithmetic.c',TOOLS/'ports/common/tests/runtime_check.c'],data=256,stack=8192,extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(TOOLS/'ports/esp32/include'),'-I'+str(TOOLS/'ports/arm64/include'),'-I'+str(ROOT/'kernel/kernel_arm64'),'-I'+str(ROOT/'cmds/x86'),'-DQ9E_TOOL_NAME="runtimecheck"'])
