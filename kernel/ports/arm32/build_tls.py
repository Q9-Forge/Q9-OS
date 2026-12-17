"""Optional local wolfSSL client. Only use explicitly supplied trust roots."""
import argparse
import ssl as pem_ssl
import re
from pathlib import Path
import subprocess as sp
from program_builder import ProgramBuilder, here, root, package, ARM32_MODULE_SYNC, check_command

parser=argparse.ArgumentParser()
for item in ('wolfssl','roots','tools','out'):
    parser.add_argument('--'+item,type=Path,required=True)
parser.add_argument('--test',action='store_true')
args=parser.parse_args()
ssl,roots,tools,out=(p.resolve() for p in (args.wolfssl,args.roots,args.tools,args.out))
if sp.check_output(['git','rev-parse','HEAD'],cwd=ssl,text=True).strip()!='3c5eead44904df64e6a5a1f4ebdce377d35a849a':
    parser.error('unexpected wolfSSL revision')
sp.run(['git','diff','--quiet','HEAD'],cwd=ssl,check=True)
builder=ProgramBuilder(out,tools)
src=root/'manager/network/tls'
lib=root/'lib/q9rt/paramblock'
flags=[v for v in builder.flags if not v.startswith('-I') and v not in ('-Wall','-Wextra','-Werror')]
flags+=['-DQ9_RNG_DRIVER="bcmrng"','-DWOLFSSL_USER_SETTINGS',f'-I{src}',f'-I{ssl}',
        f'-I{root}/include',f'-I{root}/lib/q9rt',f'-I{root}/kernel/paramblock',f'-I{root}/kernel/core']
files=[src/'client.c']
for directory,names in [(ssl/'src','ssl internal keys tls tls13 wolfio'),
    (ssl/'wolfcrypt/src','aes asn ecc hash hmac memory coding signature random sha sha256 sha512 sp_int wc_port wolfmath wc_encrypt error rsa kdf pwdbased')]:
    files.extend(directory/(name+'.c') for name in names.split())
pem=roots.read_bytes()
certs=re.findall(rb'-----BEGIN CERTIFICATE-----[A-Za-z0-9+/=\r\n]+-----END CERTIFICATE-----',pem)
if not certs or b'PRIVATE KEY' in pem:
    parser.error('expected a public PEM CA bundle')
# Keep the whole bundle within the serial loader's boot stack limit.
ders=[pem_ssl.PEM_cert_to_DER_cert(p.decode('ascii')) for p in certs]
(out/'roots.bin').write_bytes(b''.join(len(d).to_bytes(2,'big')+d for d in ders))
(out/'roots.S').write_text('.section .rodata\n.global roots_start,roots_end\nroots_start:\n.incbin "roots.bin"\nroots_end:\n')
objs=[builder.compile(f,'https_'+f.stem,'-DQ9_TLS',f'-I{lib}/SPF/BSD')
      for f in (lib/'sockets.c',lib/'resolver.c',src.parent/'paramblock/wget.c')]
elf=out/'wget.elf'
sp.run([builder.cc,*flags,'-Wl,--gc-sections,--emit-relocs,--defsym=state_size=16384',
        '-T',here/'module.ld',builder.start,*objs,*files,'-Wa,-I'+str(out),out/'roots.S',
        builder.rt,builder.low,'-lc','-lgcc','-o',elf],check=True)
data=package(elf.read_bytes(),'wget',0x101)
check_command('ARM32','wget',data,ARM32_MODULE_SYNC)
(out/'wget.mod').write_bytes(data)
print('Validated HTTPS wget',len(data),len(certs),'public certificates')

if args.test:
    fixture=out/'tls_fixture'
    tests=src.parent/'tests'
    sp.run(['cc','-Os','-DQ9_TLS_HOST_TEST','-DWOLFSSL_USER_SETTINGS',f'-I{src}',f'-I{ssl}',
            tests/'tls_fixture.c',*files,'-o',fixture],check=True)
    sp.run(['python3',tests/'test_tls.py',fixture],check=True)
