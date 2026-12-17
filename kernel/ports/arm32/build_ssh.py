"""Optional local prototype. Never fetch, distribute or enroll credentials."""
from pathlib import Path
import argparse
import sys
import subprocess as sp
from program_builder import ProgramBuilder, here, root, package, ARM32_MODULE_SYNC, check_command

from q9build.wolf import ssh_sources

parser=argparse.ArgumentParser()
for item in ('wolfssl','wolfssh','tools','out'):
    parser.add_argument('--'+item,type=Path,required=True)
parser.add_argument('--test',action='store_true')
args=parser.parse_args()
ssl,ssh,tools,out=(p.resolve() for p in (args.wolfssl,args.wolfssh,args.tools,args.out))
builder=ProgramBuilder(out,tools)
src=root/'manager/network/ssh'
# Keep the freestanding ARM C headers ahead of any Q9-Tools libc shims
# when compiling upstream code. Only the runtime uses the tools headers.
flags=[v for v in builder.flags if not v.startswith('-I') and v not in ('-Wall','-Wextra','-Werror')]
library=['-DWOLFSSL_USER_SETTINGS','-DQ9_WOLFSSH_CLIENT',f'-I{src}',f'-I{ssl}',f'-I{ssh}']
flags+=['-DQ9_RNG_DRIVER="bcmrng"',*library,
        f'-I{root}/include',f'-I{root}/lib/q9rt',f'-I{root}/kernel/paramblock',f'-I{root}/kernel/core']
files=[src/'session.c', root/'lib/terminal/vt.c',src/'q9ssh.c',src/'client.c']
files.extend(ssh_sources(ssl,ssh))
for tool in ('q9ssh','ssh','scp'):
    elf=out/(tool+'.elf')
    sources=files if tool=='q9ssh' else [src/'frontend.c']
    extra=['-DQ9_COPY'] if tool=='scp' else []
    sp.run([builder.cc,*flags,'-Wl,--gc-sections,--emit-relocs,--defsym=state_size=16384',
            '-T',here/'module.ld',builder.start,*extra,*sources,builder.rt,builder.low,'-lgcc','-o',elf],check=True)
    data=package(elf.read_bytes(),tool,0x101)
    check_command('ARM32',tool,data,ARM32_MODULE_SYNC)
    (out/(tool+'.mod')).write_bytes(data)
    print('Validated optional command',tool,len(data))
if args.test:
    fixture=out/'ssh_fixture'
    tests=src.parent/'tests'
    sp.run(['cc','-Os',*library,tests/'ssh_fixture.c',files[0],*files[4:],'-o',fixture],check=True)
    sp.run([sys.executable,tests/'test_ssh.py',fixture],check=True)
