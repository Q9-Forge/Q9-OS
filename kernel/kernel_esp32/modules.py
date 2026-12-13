"""Build native Q9 resident modules from repository C sources, not substitutes."""
import os,subprocess,struct,json
from relocations import relocation_table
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
SYSCALL=ROOT/'cmds/esp32/syscall.S'
run([os.environ.get('HOSTCC','cc'),'-std=c11','-DQ9X_HOSTED','-DQ9X_MODULE_SYNC=0x5854','-I'+str(K),'-I'+str(ROOT/'kernel/kernel_common'),K/'q9x86_modfix.c',ROOT/'kernel/kernel_common/q9k_module.c','-o',OUT/'modfix'])
symbols=subprocess.check_output([PREFIX+'nm',OUT/'kernel.elf'],text=True)
kernel_size=int(next(line.split()[0] for line in symbols.splitlines() if line.endswith(' __kernel_flash_size')),16)
next_offset=0x10000+kernel_size
disk_commands=False

def build(name,sources,kind=1,data=256,stack=4096,extra=(),config=False,platform=False):
 global next_offset
 offset=next_offset;base=0x400d0000+offset;dbase=0x3f400000+offset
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
  if platform and Path(src).name=='flash_rom.c':
   source_flags=[f for f in source_flags if f!='-mabi=call0']+['-mabi=windowed']
  if canonical and Path(src).name=='q9rt.c':
   source_flags += ['-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset']
  run([CC,*source_flags,'-c',src,'-o',obj]);objects.append(obj)
 script=work/'module.ld'
 iram=''
 if platform:
  iram=f""" .platform_iram 0x40080000 : AT(SIZEOF(.text)+SIZEOF(.rodata)) {{
    *2.o(.literal* .text*) *3.o(.literal* .iram.context) . = ALIGN(4);
  }}
  __platform_iram_start = ADDR(.platform_iram);
  __platform_iram_end = ADDR(.platform_iram)+SIZEOF(.platform_iram);
  __platform_iram_load = {dbase:#x}+SIZEOF(.text)+SIZEOF(.rodata);
  ASSERT(__platform_iram_end<=0x40084000,"platform IRAM overlaps kernel vectors")
"""
 script.write_text(f'''ENTRY(mod_entry)
SECTIONS {{
 {iram}
 .text {base:#x} : AT(0) {{ KEEP(*(.head)) *(.literal* .text*) . = ALIGN(4); }}
 .rodata ({dbase:#x} + SIZEOF(.text)) : AT(SIZEOF(.text)) {{ *(.rodata*) . = ALIGN(4); }}
 .forbidden (NOLOAD) : {{ *(.data* .bss* .sdata* .sbss* COMMON) }}
 ASSERT(SIZEOF(.forbidden)==0,"modules must use their per-instance state")
 ASSERT(SIZEOF(.text)+SIZEOF(.rodata)<65536,"module exceeds 64 KiB text/constant profile")
 __entry_offset = mod_entry - {base:#x};
 /DISCARD/ : {{ *(.eh_frame .comment .note.*) }}
 .xtensa.info 0 : {{ *(.xtensa.info) }}
 .xt.prop 0 : {{ *(.xt.prop*) }}
 .xt.lit 0 : {{ *(.xt.lit*) }}
}}
PROVIDE(Cache_Read_Disable_rom = 0x40009ab8);
PROVIDE(Cache_Read_Enable_rom = 0x40009a84);
PROVIDE(Cache_Flush_rom = 0x40009a14);
PROVIDE(esp_rom_spiflash_erase_sector = 0x40062ccc);
PROVIDE(esp_rom_spiflash_write = 0x40062d50);
''')
 elf=work/(name+'.elf')
 run([CC,'-mabi=call0','-nostdlib','-Wl,--gc-sections,--emit-relocs','-T',script,*objects,'-o',elf])
 image=MODS/f'{offset:06x}-{name}.bin'
 run([PREFIX+'objcopy','-O','binary','--only-section=.text','--only-section=.rodata',*(['--only-section=.platform_iram'] if platform else []),elf,image])
 # q9x86_modfix appends the CRC trailer and fixes size and header parity.
 content=bytearray(image.read_bytes())
 if disk_commands:
  text_size,table_offset,fixes=relocation_table(elf)
  if table_offset!=len(content):raise ValueError('unexpected native image layout')
  struct.pack_into('<III',content,0x48,0x31525851,text_size,table_offset) # QXR1
  content.extend(struct.pack('<I',len(fixes)//8)+fixes)
 image.write_bytes(content)
 run([OUT/'modfix',image])
 seal_crc(image)
 next_offset += 0x10000 if disk_commands else image.stat().st_size

cfg=['-I'+str(K/'tests/modules')]
build('platform',[ROOT/'driver/system/esp32/platform.c',ROOT/'driver/system/esp32/flash_rom.c',ROOT/'driver/system/esp32/flash_bridge.S'],kind=12,data=4128,platform=True)
build('init',[ROOT/'tools/image/x86/init.S'],config=True,extra=cfg+['-DQ9_INIT_CPU=0x5854','-DQ9_INIT_PROCS=8','-DQ9_INIT_NAME="Q9-OS ESP32"','-DQ9_INIT_REV="Q9-OS/Xtensa"'])
build('ioman',[ROOT/'ioman/ioman_esp32/entry.S',ROOT/'ioman/ioman_esp32/calls.c',*[ROOT/'ioman/ioman_common'/f'{n}.c' for n in ['q9ioman','q9ioman_dev','q9ioman_alias']]],kind=12,data=1024,extra=['-I'+str(ROOT/'ioman/ioman_common')])
build('scf',[ROOT/'manager/scf/scf_esp32/entry.c',ROOT/'manager/scf/scf_common/q9scf.c',ROOT/'kernel/kernel_common/q9k_string.c'],kind=13,data=128,extra=['-I'+str(ROOT/'manager/scf/scf_common')])
build('scesp32',[ROOT/'driver/scf/scesp32/scesp32.c'],kind=14,data=32)
build('term',[ROOT/'tools/image/x86/desc_term.S'],config=True,extra=cfg+['-DQ9_TERM_PORT=0x3ff40000','-DQ9_TERM_DRIVER="scesp32"'])
build('nuldrv',[ROOT/'driver/scf/null/null_esp32/entry.c',ROOT/'driver/scf/null/null_common/q9null.c'],kind=14,data=32)
build('null',[ROOT/'tools/image/x86/desc_n0.S'],config=True,extra=cfg)
build('rbf',[ROOT/'manager/rbf/rbf_esp32/entry.c',ROOT/'manager/rbf/rbf_common/q9rbf.c'],kind=13,data=128,extra=['-I'+str(ROOT/'manager/rbf/rbf_common')])
build('rbesp32',[ROOT/'driver/rbf/mapped/mapped.c',ROOT/'driver/rbf/ramflash_esp32/ramflash.c'],kind=14,data=32,
      extra=['-Dq9_mapped_init=mod_entry','-DQ9_MAPPED_SECTORS=8064','-DQ9_MAPPED_BASE=0x3f400000','-DQ9_MAPPED_COMMIT=flash_commit'])
build('dd',[ROOT/'tools/image/x86/desc_dd.S'],config=True,extra=cfg+['-DQ9_DD_PORT=0x3f400000','-DQ9_DD_DRIVER="rbesp32"'])
build('pipeman',[ROOT/'manager/pipe/pipe_esp32/entry.c',ROOT/'manager/pipe/pipe_common/q9pipe.c',ROOT/'manager/pipe/pipe_common/pipe.c',ROOT/'kernel/kernel_common/q9k_string.c'],kind=13,data=2560,extra=['-I'+str(ROOT/'manager/pipe/pipe_common')])
build('pipe',[ROOT/'tools/image/x86/desc_pipe.S'],config=True,extra=cfg)
# Only sysgo resides in Q9Boot; the shell and session programs load from disk.
session_flags=['-I'+str(ROOT/'cmds/x86'),'-I'+str(ROOT/'cmds/common'),'-DQ9_PLATFORM_NAME="ESP32"','-DQ9_SYSTEM_BANNER=""']
build('sysgo',[ROOT/'cmds/esp32/entry.S',SYSCALL,ROOT/'cmds/common/q9rt.c',ROOT/'cmds/common/sysgo.c'],data=256,stack=8192,extra=session_flags)
# Command link addresses are ELF origins only; QXR1 carries their relocations.
next_offset=0x230000
disk_commands=True
for name,data in [('q9sh',8192),('login',256),('tsmon',256)]:
 if name=='q9sh':
  sources=[ROOT/'cmds/esp32/entry.S',SYSCALL,ROOT/'cmds/common/q9rt.c',ROOT/'cmds/lib/q9param.c',TOOLS/'ports/esp32/arithmetic.c',ROOT/'cmds/q9sh/q9sh.c']
  extra=session_flags+['-DQ9SH_Q9_RUNTIME','-DQ9SH_NO_NATIVE_MAIN','-DQ9SH_PLATFORM_NAME=\"ESP32\"']
 else:
  sources=[ROOT/'cmds/esp32/entry.S',SYSCALL,ROOT/'cmds/common/q9rt.c',ROOT/f'cmds/common/{name}.c']
  extra=session_flags
 build(name,sources,data=data,stack=8192,extra=extra)
tool_manifest=json.loads((TOOLS/'ports/common/commands.json').read_text())
for name,item in tool_manifest.items():
 build(name,[ROOT/'cmds/esp32/tools_entry.S',SYSCALL,ROOT/'cmds/common/q9rt.c',TOOLS/'ports/esp32/start.c',TOOLS/'ports/esp32/runtime.c',TOOLS/'ports/esp32/arithmetic.c',TOOLS/item['source']],data=18700 if name=='dir' else 4096 if name=='debug' else 512,stack=8192 if name in ('echo','mdir','mfree','procs','date','tmode','dir','list','copy','del','makdir','ident','sleep') else min(item.get('stack',16384),16384),extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(TOOLS/'ports/esp32/include'),'-I'+str(TOOLS/'ports/common/include'),'-I'+str(TOOLS/'ports/arm64/include'),'-I'+str(ROOT/'kernel/kernel_arm64'),'-I'+str(ROOT/'cmds/x86'),'-I'+str(ROOT/'cmds/common'),f'-DQ9E_TOOL_NAME="{name}"'])
build('porttest',[ROOT/'cmds/esp32/entry.S',SYSCALL,ROOT/'cmds/common/q9rt.c',HERE/'tests/porttest.c'],extra=['-I'+str(ROOT/'cmds/x86'),'-I'+str(ROOT/'cmds/common')])

build('runtimecheck',[ROOT/'cmds/esp32/tools_entry.S',SYSCALL,ROOT/'cmds/common/q9rt.c',TOOLS/'ports/esp32/start.c',TOOLS/'ports/esp32/runtime.c',TOOLS/'ports/esp32/arithmetic.c',TOOLS/'ports/common/tests/runtime_check.c'],data=256,stack=8192,extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(TOOLS/'ports/esp32/include'),'-I'+str(TOOLS/'ports/common/include'),'-I'+str(TOOLS/'ports/arm64/include'),'-I'+str(ROOT/'kernel/kernel_arm64'),'-I'+str(ROOT/'cmds/x86'),'-I'+str(ROOT/'cmds/common'),'-DQ9E_TOOL_NAME="runtimecheck"'])
