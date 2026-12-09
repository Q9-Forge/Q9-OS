#!/usr/bin/env python3
"""Build canonical Q9-Tools using the shared native runtime and x86 entry ABI."""
import json,os,subprocess,sys
from pathlib import Path
root=Path(__file__).resolve().parents[2]
out=Path(sys.argv[1]).resolve();out.mkdir(parents=True,exist_ok=True)
tools=Path(os.environ.get('Q9_TOOLS_ROOT',root.parent/'Q9-Tools')).resolve()
cc=os.environ.get('CC','clang');ld=os.environ.get('LD','ld.lld')
manifest=json.loads((tools/'ports/common/commands.json').read_text())
flags=['--target=i386-unknown-none-elf','-march=i386','-std=c11','-Os','-ffreestanding','-fno-builtin','-fpie','-fvisibility=hidden','-fno-jump-tables','-fno-stack-protector','-fno-asynchronous-unwind-tables','-ffunction-sections','-fdata-sections','-mgeneral-regs-only','-Wall','-Wextra','-Werror','-D__Q9_X86__',*[f'-I{p}' for p in [tools/'ports/x86/include',tools/'ports/common/include',tools/'ports/arm64/include',root/'kernel/kernel_arm64',root/'kernel/kernel_x86',root/'kernel/kernel_common',root/'include',root/'cmds/x86',root/'cmds/common']]]
def run(args):subprocess.run([str(a) for a in args],check=True)
def compile(source,name,extra=()):
 obj=out/(name+'.o');run([cc,*flags,*extra,'-c',source,'-o',obj]);return obj
runtime=compile(tools/'ports/x86/runtime.c','tools_runtime')
low=compile(root/'cmds/common/q9rt.c','tools_low',('-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset'))
arithmetic=compile(tools/'ports/esp32/arithmetic.c','tools_arithmetic')
for name,item in manifest.items():
 state=18700 if name=='dir' else 4096 if name=='debug' else 512
 entry=compile(root/'cmds/x86/q9rt_x86_entry.S',name+'_entry',(f'-DQ9X_MOD_NAME="{name}"',f'-DQ9X_MOD_DATA={state}',f'-DQ9X_MOD_STACK={item.get("stack",16384)}'))
 start=compile(tools/'ports/x86/start.c',name+'_crt',(f'-DQ9X_TOOL_NAME="{name}"',))
 program=compile(tools/item['source'],name+'_tool',('-Wno-deprecated-non-prototype',) if name=='iso2kr' else ())
 elf=out/(name+'.elf')
 run([ld,'-m','elf_i386','-static','--gc-sections','--emit-relocs','-T',root/'cmds/x86/q9prog_x86.ld','-o',elf,entry,start,low,runtime,arithmetic,program])
 relocs=subprocess.check_output(['llvm-readelf','-r',elf],text=True)
 import re
 if re.search(r'R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X)\s',relocs):raise SystemExit(name+': unsupported absolute/GOT relocation')
 run(['llvm-objcopy','-O','binary','--only-section=.text',elf,out/name])
 (out/name).write_bytes((out/name).read_bytes()+b'\0'*4)
 run([out/'q9x86_modfix',out/name])
 sys.path.insert(0,str(root/'kernel/kernel_esp32'))
 from seal import seal_crc
 seal_crc(out/name)
