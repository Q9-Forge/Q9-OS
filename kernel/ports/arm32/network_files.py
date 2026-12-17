"""Stage just the network components without pruning the base distribution."""
import os
from pathlib import Path
import sys

commands = ('ping', 'netcheck', 'netget', 'ifconfig', 'netstat', 'tcpecho')
modules = ('wifipi', 'netip', 'sockman', 'sock')

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools/image/common'))
    from distribution import stage
    out = Path(sys.argv[1])
    from program_builder import ProgramBuilder
    tools=Path(sys.argv[2]).resolve()
    builder=ProgramBuilder(out,tools)
    for name in ('ifconfig','netstat'):
        builder.build(name,[tools/'NETWORK'/name/(name+'.c'),
                            Path(__file__).resolve().parents[3]/'lib/q9rt/paramblock/net_tools.c'],
                      ['-fno-strict-aliasing'],state=4096)
    prefix = os.environ.get('Q9_DD_SUBDIR', '')
    if prefix and not (prefix.isascii() and prefix.replace('_','a').isalnum()):
        raise ValueError('Invalid Q9_DD_SUBDIR')
    files = {str(Path(prefix)/directory/name): out/(name+'.mod')
             for directory, names in [('CMDS', commands), ('MODULES', modules)]
             for name in names}
    stage(out/'rootfs/DD', files, index_name='network.json')
