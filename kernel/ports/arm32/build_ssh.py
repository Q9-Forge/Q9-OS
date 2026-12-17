"""Optional local prototype. Never fetch, distribute or enroll credentials."""
from pathlib import Path
import argparse
import sys
import subprocess as sp
from program_builder import ProgramBuilder, here, root, package, ARM32_MODULE_SYNC, check_command

parser=argparse.ArgumentParser()
for item in ('wolfssl','wolfssh','tools','out'):
    parser.add_argument('--'+item,type=Path,required=True)
parser.add_argument('--test',action='store_true')
args=parser.parse_args()
ssl,ssh,tools,out=(p.resolve() for p in (args.wolfssl,args.wolfssh,args.tools,args.out))
for directory,revision in ((ssl,'3c5eead44904df64e6a5a1f4ebdce377d35a849a'),
                           (ssh,'8221e4ee48c93da6cea3325a91de2ecc00ae5f56')):
    if sp.check_output(['git','rev-parse','HEAD'],cwd=directory,text=True).strip()!=revision:
        parser.error('unexpected upstream revision')
    sp.run(['git','diff','--quiet','HEAD'],cwd=directory,check=True)
builder=ProgramBuilder(out,tools)
src=root/'manager/network/ssh'
# Keep the freestanding ARM C headers ahead of any Q9-Tools libc shims
# when compiling upstream code. Only the runtime uses the tools headers.
flags=[v for v in builder.flags if not v.startswith('-I') and v not in ('-Wall','-Wextra','-Werror')]
library=['-DWOLFSSL_USER_SETTINGS',f'-I{src}',f'-I{ssl}',f'-I{ssh}']
flags+=['-DQ9_RNG_DRIVER="bcmrng"',*library,
        f'-I{root}/include',f'-I{root}/lib/q9rt',f'-I{root}/kernel/paramblock',f'-I{root}/kernel/core']
files=[src/'session.c',src/'q9ssh.c']
for directory,names in [(ssh/'src','ssh internal io port log ossh'),
    (ssl/'wolfcrypt/src','aes asn ecc hash hmac memory coding signature random sha256 sha512 sp_int wc_port wolfmath wc_encrypt error')]:
    files.extend(directory/(name+'.c') for name in names.split())
elf=out/'q9ssh.elf'
sp.run([builder.cc,*flags,'-Wl,--gc-sections,--emit-relocs,--defsym=state_size=16384',
        '-T',here/'module.ld',builder.start,*files,builder.rt,builder.low,'-lgcc','-o',elf],check=True)
data=package(elf.read_bytes(),'q9ssh',0x101)
check_command('ARM32','q9ssh',data,ARM32_MODULE_SYNC)
(out/'q9ssh.mod').write_bytes(data)
print('Validated optional SSH command',len(data))

if args.test:
    fixture=out/'ssh_fixture'
    tests=src.parent/'tests'
    sp.run(['cc','-Os',*library,tests/'ssh_fixture.c',files[0],*files[2:],'-o',fixture],check=True)
    sp.run([sys.executable,tests/'test_ssh.py',fixture],check=True)
