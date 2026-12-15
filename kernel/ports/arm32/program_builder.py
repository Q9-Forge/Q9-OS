"""Build private ARM32 programs against the shared parameter-block runtime."""
from pathlib import Path
import os
import subprocess
from pack_module import package
from q9build.module_format import ARM32_MODULE_SYNC, check_command

here = Path(__file__).resolve().parent
root = here.parents[2]


class ProgramBuilder:
    def __init__(self, out, tools):
        out.mkdir(parents=True, exist_ok=True)
        self.out = out
        self.common = common = tools/'ports/common'
        self.cc = os.getenv('CROSS_COMPILE','arm-none-eabi-')+'gcc'
        self.flags = ['-mcpu=arm1176jzf-s','-marm','-mfloat-abi=soft','-mno-unaligned-access',
                 '-ffreestanding','-nostdlib','-fpic','-msingle-pic-base','-mpic-register=r9',
                 '-mno-pic-data-is-text-relative','-fno-jump-tables','-Os','-Wall','-Wextra','-Werror',
                 '-ffunction-sections','-fdata-sections','-fno-builtin','-D__Q9_ARM32__',
                 f'-DQ9X_MODULE_SYNC={ARM32_MODULE_SYNC}',
                 *['-I'+str(p) for p in (common/'paramblock',common/'include',common,
                    root/'kernel/native',root/'kernel/core',root/'kernel/paramblock',root/'include',root/'lib/q9rt',root/'lib/q9rt/paramblock')]]
        self.rt = self.compile(here/'tool_runtime.c','runtime')
        self.low = self.compile(root/'lib/q9rt/q9rt.c','low','-Dq9_gblkmp=q9_native_gblkmp','-Dmemcpy=q9_low_memcpy','-Dmemset=q9_low_memset')
        self.start = self.compile(here/'program_entry.S','entry')

    def compile(self, src, name, *opts):
        obj = self.out/(name+'.o')
        subprocess.run([self.cc,*self.flags,*opts,'-c',src,'-o',obj],check=True)
        return obj

    def build(self, name, sources, extra=(), native=False, state=512):
        startup = root/'lib/q9rt/paramblock/program_start.c' if native else self.common/'paramblock/start.c'
        crt = self.compile(startup,name+'_crt',f'-DQ9_TOOLS_NAME="{name}"')
        objs = [self.compile(src,f'{name}_{i}',*extra) for i,src in enumerate(sources)]
        elf = self.out/(name+'.elf')
        state = (state+7)&~7
        subprocess.run([self.cc,*self.flags,'-Wl,--gc-sections,--emit-relocs',
                        f'-Wl,--defsym=state_size={state}','-T',here/'module.ld',
                        self.start,crt,*objs,self.rt,self.low,'-lgcc','-o',elf],check=True)
        data = package(elf.read_bytes(),name,0x101)
        check_command('ARM32',name,data,ARM32_MODULE_SYNC)
        path = self.out/(name+'.mod')
        path.write_bytes(data)
        return path
