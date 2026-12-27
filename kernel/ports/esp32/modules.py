"""Build native Q9 resident modules from repository C sources, not substitutes."""
import sys,os,subprocess,struct,json
from relocations import relocation_table
from pathlib import Path
from flash_layout import VOLUME_BASE, SECTORS, RADIO
from sync_config import COMMAND_ORIGIN, COMMAND_LIMIT, BLOCK_SIZE
from build import ROOT,HERE,OUT,CC,FLAGS,run
TOOLS=Path(os.environ.get('Q9_TOOLS_ROOT', ROOT.parent/'Q9-Tools')).resolve()
if not (TOOLS/'ports/esp32/runtime.c').is_file():
 raise SystemExit(f'Q9-Tools ESP32 runtime missing: {TOOLS}; set Q9_TOOLS_ROOT')
MODS=OUT/'modules'
MODS.mkdir(exist_ok=True)
for old in MODS.glob("*.bin"):
 old.unlink()
PREFIX=CC.removesuffix('gcc')
SYSCALL=ROOT/'lib/q9rt/esp32/syscall.S'
run([os.environ.get('HOSTCC','cc'),'-std=c11','-DQ9X_HOSTED','-DQ9X_MODULE_SYNC=0x5854','-I'+str(ROOT/'kernel/core'),ROOT/'tools/q9build/modfix.c',ROOT/'kernel/core/q9k_module.c','-o',OUT/'modfix'])
symbols=subprocess.check_output([PREFIX+'nm',OUT/'kernel.elf'],text=True)
kernel_size=int(next(line.split()[0] for line in symbols.splitlines() if line.endswith(' __kernel_flash_size')),16)
next_offset=0x10000+kernel_size
disk_commands=False

run([sys.executable,ROOT/'tools/image/common/scf_options.py',OUT/'scf_options.inc'])

def build(name,sources,kind=1,data=256,stack=4096,extra=(),config=False,platform=False,module=None):
 # name: build directory and image file; module: name in the module header (default: name)
 global next_offset
 offset=next_offset;base=0x400d0000+offset;dbase=0x3f400000+offset
 work=OUT/name;work.mkdir(exist_ok=True)
 flags=FLAGS+['-I'+str(OUT),'-fno-jump-tables',*extra]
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
.asciz "{module or name}"
.balign 4
''')
  sources=[h,*sources]
 for num,src in enumerate(sources):
  obj=work/f'{num}.o'
  source_flags=flags.copy()
  if platform and Path(src).name=='flash_rom.c':
   source_flags=[f for f in source_flags if f!='-mabi=call0']+['-mabi=windowed']+(['-mlongcalls'] if RADIO else [])
  if canonical and Path(src).name=='q9rt.c':
   source_flags += ['-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset']
  run([CC,*source_flags,'-c',src,'-o',obj]);objects.append(obj)
 script=work/'module.ld'
 iram=''
 if platform:
  origin=0x40090000 if RADIO else 0x40080000
  iram=f""" .platform_iram {origin:#x} : AT(SIZEOF(.text)+SIZEOF(.rodata)) {{
    *2.o(.literal* .text*) *3.o(.literal* .iram.context) . = ALIGN(4);
  }}
  __platform_iram_start = ADDR(.platform_iram);
  __platform_iram_end = ADDR(.platform_iram)+SIZEOF(.platform_iram);
  __platform_iram_load = {dbase:#x}+SIZEOF(.text)+SIZEOF(.rodata);
  ASSERT(__platform_iram_end<={origin+0x4000:#x},"platform IRAM overlaps kernel vectors")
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
 # modfix appends the CRC trailer and fixes size and header parity.
 content=bytearray(image.read_bytes())
 if disk_commands:
  text_size,table_offset,fixes=relocation_table(elf)
  if table_offset!=len(content):raise ValueError('unexpected native image layout')
  struct.pack_into('<III',content,0x48,0x31525851,text_size,table_offset) # QXR1
  content.extend(struct.pack('<I',len(fixes)//8)+fixes)
 image.write_bytes(content)
 run([OUT/'modfix',image])
 next_offset += 0x10000 if disk_commands else image.stat().st_size

build('platform',[ROOT/'driver/system/esp32/platform.c',ROOT/'driver/system/esp32/flash_rom.c',ROOT/'driver/system/esp32/flash_bridge.S'],kind=12,data=4128,platform=True)
build('init',[ROOT/'tools/image/common/init.S'],config=True,extra=['-DQ9_INIT_CPU=0x5854','-DQ9_INIT_PROCS=8','-DQ9_INIT_NAME="Q9-OS/ESP32"','-DQ9_INIT_REV="0.1"'])
build('ioman',[HERE/'ioman_entry.S',HERE/'ioman_calls.c',*[ROOT/'ioman/paramblock'/f'{n}.c' for n in ['q9ioman','q9ioman_dev','q9ioman_alias']]],kind=12,data=1024,extra=['-I'+str(ROOT/'ioman/paramblock')])
build('scf',[ROOT/'manager/scf/scf_esp32/entry.c',ROOT/'manager/scf/scf_common/q9scf.c',ROOT/'kernel/core/q9k_string.c'],kind=13,data=128,extra=['-I'+str(ROOT/'manager/scf/scf_common')])
def char_driver(name, source, start):
 size=64
 build(name,[ROOT/'manager/scf/scf_common/char_adapter.c',ROOT/source,ROOT/'kernel/core/q9k_string.c'],kind=14,data=size,
       extra=['-DQ9_CHAR_C_ENTRY',f'-DQ9_CHAR_BYTES={size}',f'-DQ9_CHAR_START={start}'])

char_driver('scesp32','driver/scf/scesp32/scesp32.c','q9_esp_uart_start')
build('term',[ROOT/'tools/image/common/desc_term.S'],config=True,extra=['-DQ9_TERM_PORT=0x3ff40000','-DQ9_TERM_DRIVER="scesp32"'])
build('w',[ROOT/'tools/image/common/desc_term.S'],config=True,extra=['-DQ9_TERM_SELECTOR','-DQ9_TERM_PORT=0','-DQ9_TERM_DRIVER="scwin"'])
char_driver('nuldrv','driver/scf/null/q9null.c','q9_null_start')
build('null',[ROOT/'tools/image/common/desc_n0.S'],config=True)
build('rbf32',[ROOT/'manager/rbf/rbf_esp32/entry.c',ROOT/'manager/rbf/rbf_common/q9rbf.c',ROOT/'manager/rbf/common/rbf_format.c',ROOT/'manager/rbf/rbf_esp32/bswap.c'],kind=13,data=128,extra=['-I'+str(ROOT/'manager/rbf/rbf_common')],module='rbf')
block_bytes=48
build('rbesp32',[ROOT/'driver/block/common/block_adapter.c',ROOT/'driver/block/mapped/mapped.c',
                 HERE/'ramflash.c'],kind=14,data=block_bytes,
      extra=['-Dq9_block_init=mod_entry','-DQ9_BLOCK_BIND=q9_mapped_bind',f'-DQ9_BLOCK_BYTES={block_bytes}',
             f'-DQ9_MAPPED_SECTORS={SECTORS}',f'-DQ9_MAPPED_BASE={VOLUME_BASE}','-DQ9_MAPPED_COMMIT=flash_commit'])
flash_name='f0'
build(flash_name,[ROOT/'tools/image/common/desc_dd.S'],config=True,extra=[f'-DQ9_DD_NAME="{flash_name}"',f'-DQ9_DD_PORT={VOLUME_BASE}','-DQ9_DD_DRIVER="rbesp32"'])
build('pipeman',[ROOT/'manager/pipe/pipe_esp32/entry.c',ROOT/'manager/pipe/pipe_common/q9pipe.c',ROOT/'manager/pipe/pipe_common/pipe.c',ROOT/'kernel/core/q9k_string.c'],kind=13,data=2560,extra=['-I'+str(ROOT/'manager/pipe/pipe_common')])
build('pipe',[ROOT/'tools/image/common/desc_pipe.S'],config=True)
if RADIO:
 build('sockman',[ROOT/'manager/network/esp32/entry.c',ROOT/'manager/network/paramblock/sockman.c',
       ROOT/'driver/network/esp32/socket.c',ROOT/'kernel/core/q9k_string.c'],kind=13,data=128)
 build('sock',[ROOT/'tools/image/common/desc_sock.S'],config=True)
 rt=ROOT/'lib/q9rt'
 bsd=rt/'paramblock'
 build('wget',[rt/'esp32/tools_entry.S',SYSCALL,rt/'q9rt.c',ROOT/'kernel/core/q9k_string.c',
       ROOT/'driver/network/esp32/control.c',bsd/'resolver.c',bsd/'sockets.c',ROOT/'manager/rbf/rbf_esp32/bswap.c',
       ROOT/'manager/network/paramblock/wget.c'],data=384,stack=10240,
       extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(rt),'-I'+str(bsd/'SPF/BSD'),
              '-DQ9_BSD_STATE="esp32/bsd_state.h"','-DQ9_RESOLVER_TRANSPORT=q9_radio_resolve'])
 if os.environ.get("Q9E_SOCKPROBE")=="1":
  build('sockprobe',[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',ROOT/'kernel/core/q9k_string.c',
        ROOT/'manager/network/tests/sockprobe.c'],stack=8192,extra=['-D__Q9_XTENSA__','-I'+str(ROOT/'lib/q9rt')])
# Only sysgo resides in Q9Boot; the shell and session programs load from disk.
session_flags=['-I'+str(ROOT/'lib/q9rt'),'-DQ9_PLATFORM_NAME="ESP32"']
build('sysgo',[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',ROOT/'cmds/sysgo/sysgo.c'],data=256,stack=8192,extra=session_flags+[f'-DQ9_DEFAULT_DISK="/{flash_name}"'])
# Command link addresses are ELF origins only; QXR1 carries their relocations.
next_offset=COMMAND_ORIGIN
disk_commands=True
for name,data in [('q9sh',16384),('login',256),('tsmon',256)]:
 if name=='q9sh':
  sources=[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',ROOT/'lib/q9rt/q9param.c',TOOLS/'ports/common/paramblock/arithmetic.c',ROOT/'cmds/q9sh/q9sh.c']
  extra=session_flags+['-DQ9SH_Q9_RUNTIME','-DQ9SH_NO_NATIVE_MAIN','-DQ9SH_PLATFORM_NAME=\"ESP32\"']
 else:
  sources=[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',ROOT/f'cmds/{name}/{name}.c']
  extra=session_flags
 build(name,sources,data=data,stack=8192,extra=extra)
sys.path.insert(0, str(TOOLS/'ports/common'))
from q9_commands import commands, data_size, esp32_programs, power_operations, warnings
tool_manifest = commands(native=False)
for name,item in tool_manifest.items():
 build(name,[ROOT/'lib/q9rt/esp32/tools_entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',TOOLS/'ports/common/paramblock/start.c',TOOLS/'ports/esp32/runtime.c',TOOLS/'ports/common/paramblock/arithmetic.c',TOOLS/item['source']],data=data_size(item),stack=8192 if name in ('echo','mdir','mfree','procs','date','tmode','dir','list','copy','del','makdir','ident','sleep') else min(item.get('stack',16384),16384),extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(TOOLS/'ports/common/paramblock'),'-I'+str(TOOLS/'ports/common/include'),'-I'+str(ROOT/'kernel/native'),'-I'+str(ROOT/'lib/q9rt'),f'-DQ9_TOOLS_NAME="{name}"',*warnings(item,'gcc')])
build('porttest',[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',HERE/'tests/porttest.c'],extra=['-I'+str(ROOT/'lib/q9rt')])

build('runtimecheck',[ROOT/'lib/q9rt/esp32/tools_entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',TOOLS/'ports/common/paramblock/start.c',TOOLS/'ports/esp32/runtime.c',TOOLS/'ports/common/paramblock/arithmetic.c',TOOLS/'ports/common/tests/runtime_check.c'],data=256,stack=8192,extra=['-D__Q9_XTENSA__','-ffixed-a12','-I'+str(TOOLS/'ports/common/paramblock'),'-I'+str(TOOLS/'ports/common/include'),'-I'+str(ROOT/'kernel/native'),'-I'+str(ROOT/'lib/q9rt'),'-DQ9_TOOLS_NAME="runtimecheck"'])

shared = esp32_programs()
for name,data,flags in [
 ('reboot',256,['-DQ9_PARAMBLOCK',f"-DQ9_POWER_OPERATION={power_operations()['reboot']}"]),
 ('ddsync',2*COMMAND_LIMIT+4100,['-DQ9_SYNC_FIXED_BOOT','-DQ9_SYNC_BOOT_ADAPTER="boot_update.h"',f'-DQ9_SYNC_LIMIT={COMMAND_LIMIT}',f'-DQ9_SYNC_BLOCK={BLOCK_SIZE}']),
]:
 build(name,[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',TOOLS/shared[name]],
       data=data,stack=8192,extra=['-I'+str(ROOT/'lib/q9rt'),*flags])

# Opt-in offline diagnostic, never a resident boot module.
if os.environ.get('Q9E_NETPROBE')=='1':
 net=ROOT/'manager/network/common'
 build('netprobe',[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',
       TOOLS/'ports/common/paramblock/arithmetic.c',ROOT/'kernel/core/q9k_string.c',
       ROOT/'driver/network/esp32/station.c',net/'service.c',net/'route.c',net/'tcp.c',
       HERE/'tests/netprobe.c'],data=40960,stack=8192,
       extra=['-DQ9_PROBE_BYTES=40960','-D__Q9_XTENSA__','-I'+str(ROOT/'lib/q9rt')])

if RADIO:
 drv=ROOT/'driver/network/esp32'
 for name in ('wifijoin','ping','netstat'):
  source='wifijoin.c' if name=='wifijoin' else 'status.c'
  build(name,[ROOT/'lib/q9rt/esp32/entry.S',SYSCALL,ROOT/'lib/q9rt/q9rt.c',
        ROOT/'kernel/core/q9k_string.c',drv/'control.c',ROOT/'manager/network/esp32'/source],
        data=256,stack=8192,extra=['-D__Q9_XTENSA__','-I'+str(ROOT/'lib/q9rt'),
        '-I'+str(drv),*(['-DQ9_PING'] if name=='ping' else [])])
