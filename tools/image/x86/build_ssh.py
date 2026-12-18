"""Build private x86 SSH tools using pinned local sources only."""
from pathlib import Path
import sys
from private_program import root, build

sys.path.insert(0, str(root/'tools'))
from q9build.wolf import ssh_program_sources
from q9build.bom import expand


def package(out, ssl, ssh):
    src = root/'manager/network/ssh'
    flags = ['-include', 'q9k_module.h', '-DQ9_MODULE_ALIGNMENT=1',
             '-DQ9_SSH_STARTUP="q9ssh daemon >/null &\\r"', '-DWOLFSSL_USER_SETTINGS', '-DQ9_WOLFSSH_CLIENT', '-DQ9_RNG_DRIVER="pcrng"',
             '-I'+str(src), '-I'+str(ssl), '-I'+str(ssh)]
    sources = ssh_program_sources(root, ssl, ssh)
    for name in expand('x86','ssh'):
        build(name, sources if name=='q9ssh' else [src/'frontend.c'], out, out/'cmds',
              flags+(['-DQ9_COPY'] if name=='scp' else []), direct=True)


if __name__ == '__main__':
    package(*(Path(arg).resolve() for arg in sys.argv[1:]))
