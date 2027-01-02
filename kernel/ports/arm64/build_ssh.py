"""Build the optional disk-only SSH server from existing verified checkouts."""
from pathlib import Path
import argparse
import os
import subprocess as sp
from shared_module import build_shared
from q9build.wolf import ssh_program_sources
from q9build.bom import expand

here = Path(__file__).resolve().parent
root = here.parents[2]


def build(build_dir, tools, ssl, ssh):
    modules = build_dir / 'modules'
    out = build_dir / 'ssh'
    out.mkdir(exist_ok=True)
    src = root / 'manager/network/ssh'
    port = tools / 'ports/common'
    cc = os.environ.get('Q9A_CC', 'clang')
    flags = ['--target=aarch64-none-elf', '-mcpu=cortex-a72', '-std=c11', '-Oz',
             '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fpie',
             '-fvisibility=hidden', '-fno-jump-tables', '-mgeneral-regs-only',
             '-mstrict-align', '-ffixed-x28', '-ffunction-sections', '-fdata-sections',
             '-DWOLFSSL_USER_SETTINGS', '-DQ9_NATIVE_SSH', '-DQ9_WOLFSSH_CLIENT',
             '-DQ9_BOOT_VOLUME="/sd0"']
    flags += ['-I'+str(p) for p in (src, ssl, ssh, root/'include', root/'lib/q9rt',
                                    root/'kernel/native', root/'kernel/core',
                                    port/'include', here, root/'lib/q9rt/native')]
    for tool in expand('pi400', 'ssh'):
        objects = [modules/'start.o', modules/'plain_entry.o', modules/'q9rt_native.o']
        name = out / 'name.S'
        name.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                        'q9a_module_name: .asciz "' + tool + '"\n')
        sources = ssh_program_sources(root, ssl, ssh) if tool=='q9ssh' else [src/'frontend.c']
        for source in [*sources, port/'native_runtime.c', name]:
            obj = out / (source.stem+'.o')
            extra = ['-D__Q9_NATIVE64__=1', '-I'+str(port/'include')] if source.parent == port else []
            if tool=='scp': extra.append('-DQ9_COPY')
            sp.run([cc, *extra, *flags, '-c', source, '-o', obj], check=True)
            objects.append(obj)
        elf = out/(tool+'.elf')
        sp.run(['ld.lld', '-m', 'aarch64elf', '-static', '--gc-sections',
                '--undefined=q9a_module_name', '--emit-relocs', '--no-relax',
                '-T', here/'programs/shared_program.ld', '-o', elf, *objects], check=True)
        rows = sp.check_output(['llvm-nm', elf], text=True).splitlines()
        offset = next(int(row.split()[0], 16) for row in rows if row.endswith(' q9a_module_name'))
        image = build_shared(elf.read_bytes(), offset, 65536 if tool=="q9ssh" else 8192)
        (modules/(tool+'.mod')).write_bytes(image)
        print('Validated optional ARM64 command', tool, len(image))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('out', 'tools', 'wolfssl', 'wolfssh'):
        parser.add_argument('--'+key, type=Path, required=True)
    args = parser.parse_args()
    build(args.out.resolve(), args.tools.resolve(), args.wolfssl.resolve(), args.wolfssh.resolve())
