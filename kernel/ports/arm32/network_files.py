"""Stage just the network components without pruning the base distribution."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools'))
from q9build.bom import expand

commands = tuple(expand('pizero', 'zero_clients'))
modules = tuple(expand('pizero', 'zero_network'))

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools/image/common'))
    from distribution import stage
    out = Path(sys.argv[1])
    from program_builder import ProgramBuilder
    tools=Path(sys.argv[2]).resolve()
    builder=ProgramBuilder(out,tools)
    lib=Path(__file__).resolve().parents[3]/'lib/q9rt/paramblock'
    for name in ('ifconfig','netstat'):
        builder.build(name,[tools/'NETWORK'/name/(name+'.c'),
                            lib/'net_tools.c',lib/'sockets.c',lib/'resolver.c'],
                      ['-fno-strict-aliasing'],state=4096)
    prefix = os.environ.get('Q9_DD_SUBDIR', '')
    if prefix and not (prefix.isascii() and prefix.replace('_','a').isalnum()):
        raise ValueError('Invalid Q9_DD_SUBDIR')
    files = {str(Path(prefix)/directory/name): out/(name+'.mod')
             for directory, names in [('CMDS', commands), ('MODULES', modules)]
             for name in names}
    stage(out/'rootfs/DD', files, index_name='network.json')
