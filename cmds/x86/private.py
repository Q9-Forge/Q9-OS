"""Package freestanding C programs with private globals and local pointer fixups."""
from pathlib import Path
import os, re, struct, subprocess, sys
root = Path(__file__).resolve().parents[2]
here = root/'cmds/x86'
tools = Path(os.getenv('Q9_TOOLS_ROOT',root.parent/'Q9-Tools')).resolve()/'ports'
kernel = root/'kernel'
sys.path.insert(0,str(kernel/'kernel_esp32'))
from seal import seal_crc

def build(name, sources, out, dest, extra=(), native=False):
    work=out/('private-'+name)
    work.mkdir(parents=True,exist_ok=True)
    cc=os.environ.get('CC','clang')
    ld=os.environ.get('LD','ld.lld')
    flags=['--target=i386-unknown-none-elf','-march=i386','-std=gnu11','-Os','-ffreestanding',
           '-fno-builtin','-fno-pic','-fno-pie','-fno-stack-protector','-fwrapv',
           '-fno-asynchronous-unwind-tables','-ffunction-sections','-fdata-sections',
           '-mgeneral-regs-only','-D__Q9_X86__','-fvisibility=hidden',
           *['-I'+str(p) for p in (tools/'x86/include',tools/'common/include',tools/'arm64/include',
             here.parent/'common',kernel/'kernel_arm64',kernel/'kernel_x86',kernel/'kernel_common',root/'include',here)]]
    objs=[]
    def compile(src,*args):
        obj=work/f'{len(objs)}.o'
        subprocess.run([cc,*flags,*args,'-c',src,'-o',obj],check=True)
        objs.append(obj)
    compile(here/'q9rt_x86_entry.S','-DQ9_PRIVATE_IMAGE',f'-DQ9X_MOD_NAME="{name}"',
            '-DQ9X_MOD_DATA=process_bytes','-DQ9X_MOD_STACK=131072')
    compile(here.parent/'common/q9rt.c','-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset')
    compile(tools/'x86/runtime.c')
    compile(tools/'esp32/arithmetic.c')
    compile(here/'program_start.c' if native else tools/'x86/start.c',f'-DQ9X_TOOL_NAME="{name}"')
    for src in sources:
        compile(src,*extra)
    elf=work/'program.elf'
    subprocess.run([ld,'-m','elf_i386','-static','--gc-sections','--emit-relocs','-T',here/'private.ld','-o',elf,*objs],check=True)
    raw=work/'raw'
    subprocess.run(['llvm-objcopy','-O','binary','--only-section=.text',elf,raw],check=True)
    data=bytearray(raw.read_bytes())
    syms=subprocess.check_output(['llvm-nm',elf],text=True).splitlines()
    offset=next(int(line.split()[0],16) for line in syms if line.endswith(' copy_size'))
    struct.pack_into('<I',data,offset,len(data))
    relocs=[]
    for line in subprocess.check_output(['llvm-readelf','-r',elf],text=True).splitlines():
        if 'R_386_' not in line:continue
        addr,_,kind,*_=line.split()
        addr=int(addr,16)
        if kind=='R_386_PC32' or (addr==44 and 'process_bytes' in line):continue
        if kind!='R_386_32' or not 88<=addr<=len(data)-4:
            raise ValueError(line)
        relocs.append(addr)
    data.extend(struct.pack('<I',len(relocs)))
    for addr in relocs:data.extend(struct.pack('<I',addr))
    data.extend(bytes(4))
    dest.mkdir(parents=True,exist_ok=True)
    dest=dest/name
    dest.write_bytes(data)
    subprocess.run([out/'cmds/q9x86_modfix',dest],check=True)
    seal_crc(dest)
