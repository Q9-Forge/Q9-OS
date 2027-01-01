"""Build the disk-only TCP and UDP programs on the BSD socket library."""
from pathlib import Path
import argparse
import os
import subprocess as sp
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools'))
from shared_module import build_shared
from q9build import net_tools

here = Path(__file__).resolve().parent
root = here.parents[2]


def build(build_dir, tools):
    modules = build_dir/'modules'
    out = build_dir/'net_tools'
    out.mkdir(exist_ok=True)
    cc = os.environ.get('Q9A_CC', 'clang')
    flags = ['--target=aarch64-none-elf', '-mcpu=cortex-a72', '-std=c11', '-O2',
             '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fpie',
             '-fvisibility=hidden', '-fno-jump-tables', '-mgeneral-regs-only', '-mstrict-align',
             '-ffixed-x28', '-ffunction-sections', '-fdata-sections',
             '-Wall', '-Wextra', '-Werror', *net_tools.options(tools)]
    flags += ['-I'+str(p) for p in (here, root/'include', root/'lib/q9rt',
                                    root/'kernel/native', root/'kernel/core')]

    def compile(source, name, *extra):
        obj = out/(name+'.o')
        sp.run([cc, *flags, *extra, '-c', source, '-o', obj], check=True)
        return obj

    library = [compile(source, 'lib_'+source.stem) for source in net_tools.library(tools)]
    for name in net_tools.PROGRAMS:
        label = out/'name.S'
        label.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                         'q9a_module_name: .asciz "'+name+'"\n')
        files, session = net_tools.sources(name, tools)
        objects = [compile(source, name+'_'+source.stem, '-DQ9A_TOOL_NAME="'+name+'"',
                           *net_tools.OPTIONS.get(name, []))
                   for source in files]
        objects += [modules/'q9rt_native.o', *([modules/'plain_entry.o'] if session else [])]
        elf = out/(name+'.elf')
        sp.run(['ld.lld', '-m', 'aarch64elf', '-static', '--gc-sections',
                '--undefined=q9a_module_name', '--emit-relocs', '--no-relax',
                '-T', here/'programs/shared_program.ld', '-o', elf, modules/'start.o',
                *objects, *library, compile(label, 'name')], check=True)
        rows = sp.check_output(['llvm-nm', elf], text=True).splitlines()
        offset = next(int(row.split()[0], 16) for row in rows if row.endswith(' q9a_module_name'))
        image = build_shared(elf.read_bytes(), offset, net_tools.STACK)
        (modules/(name+'.mod')).write_bytes(image)
        print('Validated network command', name, len(image))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('out', 'tools'):
        parser.add_argument('--'+key, type=Path, required=True)
    args = parser.parse_args()
    build(args.out.resolve(), args.tools.resolve())
