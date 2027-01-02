#!/usr/bin/env python3
"""Build canonical Q9-Tools using the shared native runtime and x86 entry ABI."""
import json,os,re,subprocess,sys
from pathlib import Path
root=Path(__file__).resolve().parents[3]
out=Path(sys.argv[1]).resolve();out.mkdir(parents=True,exist_ok=True)
tools=Path(os.environ.get('Q9_TOOLS_ROOT',root.parent/'Q9-Tools')).resolve()
cc=os.environ.get('CC','clang');ld=os.environ.get('LD','ld.lld')
sys.path.insert(0, str(tools/'ports/common'))
from q9_commands import commands, data_size, warnings
manifest = commands(native=False)
from private_program import build as build_private
flags=['--target=i386-unknown-none-elf','-march=i386','-std=c11','-Os','-ffreestanding','-fno-builtin','-fpie','-fvisibility=hidden','-fno-jump-tables','-fno-stack-protector','-fno-asynchronous-unwind-tables','-ffunction-sections','-fdata-sections','-mgeneral-regs-only','-Wall','-Wextra','-Werror','-D__Q9_X86__',*[f'-I{p}' for p in [tools/'ports/common/paramblock',tools/'ports/common/include',root/'kernel/native',root/'kernel/ports/x86',root/'kernel/core',root/'kernel/paramblock',root/'include',root/'lib/q9rt/x86',root/'lib/q9rt']]]
def run(args):subprocess.run([str(a) for a in args],check=True)
def compile(source,name,extra=()):
 obj=out/(name+'.o');run([cc,*flags,*extra,'-c',source,'-o',obj]);return obj
def has_static_data(obj):
 """True for programs with writable globals. They need the private data image."""
 sizes=subprocess.check_output(['llvm-size','-A',obj],text=True).splitlines()
 return any(re.match(r'\.(data|bss)(?!\.rel\.ro)',line) and int(line.split()[1]) for line in sizes)
runtime=compile(tools/'ports/x86/runtime.c','tools_runtime')
low=compile(root/'lib/q9rt/q9rt.c','tools_low',('-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset'))
arithmetic=compile(tools/'ports/common/paramblock/arithmetic.c','tools_arithmetic')
for name,item in manifest.items():
 state=data_size(item)
 entry=compile(root/'lib/q9rt/x86/q9rt_x86_entry.S',name+'_entry',(f'-DQ9X_MOD_NAME="{name}"',f'-DQ9X_MOD_DATA={state}',f'-DQ9X_MOD_STACK={item.get("stack",16384)}'))
 start=compile(tools/'ports/common/paramblock/start.c',name+'_crt',(f'-DQ9_TOOLS_NAME="{name}"',))
 program=compile(tools/item['source'],name+'_tool',warnings(item,'clang'))
 if has_static_data(program):
  build_private(name,[tools/item['source']],out.parent,out,warnings(item,'clang'))
  continue
 elf=out/(name+'.elf')
 run([ld,'-m','elf_i386','-static','--gc-sections','--emit-relocs','-T',root/'lib/q9rt/x86/q9prog_x86.ld','-o',elf,entry,start,low,runtime,arithmetic,program])
 relocs=subprocess.check_output(['llvm-readelf','-r',elf],text=True)
 if re.search(r'R_386_(32|RELATIVE|GLOB_DAT|JUMP_SLOT|GOT32|GOT32X)\s',relocs):raise SystemExit(name+': unsupported absolute/GOT relocation')
 run(['llvm-objcopy','-O','binary','--only-section=.text',elf,out/name])
 run([out/'q9x86_modfix',out/name])
