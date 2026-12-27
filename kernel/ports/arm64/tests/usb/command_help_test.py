"""Exercise -? on an installed Pi 400 release using its idle USB shell."""
import argparse
import json
from pathlib import Path
import re

from window_hardware import InstallSerial, command


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('port')
    parser.add_argument('manifest', type=Path)
    parser.add_argument('--extra', nargs='*', default=[], help='additional installed commands')
    args = parser.parse_args()
    release = json.loads(args.manifest.read_text())
    if release['target'] != 'pi400':
        parser.error('expected a Pi 400 release manifest')
    paths = {p for p in release['files'] if p.startswith(('CMDS/', 'SCRIPTS/'))}
    for name in args.extra:
        if not re.fullmatch(r'[a-z][a-z0-9]*', name):
            parser.error('invalid extra command name')
        paths.add('CMDS/'+name)
    builtins = 'cd chd chx echo env ex exit help history kill logout printenv profile resize set setenv setup unset unsetenv ver w wait'.split()
    port = InstallSerial(args.port)
    try:
        command(port, '')
        for name in sorted(['/dd/'+p for p in paths] + builtins):
            # Use absolute command names to exercise binaries also shadowed by builtins.
            result = command(port, name+' -?')
            output = result.partition('\r')[2].removesuffix('q9$ ')
            short = re.escape(name.split('/')[-1])
            if not re.search(r'usage|syntax|purpose|options|help|'+short+r' [\[<]', output, re.I):
                raise AssertionError('missing -? output from '+name)
    finally:
        port.close()
    print(f'PASS -? for {len(paths)} installed programs and procedures and {len(builtins)} shell builtins')


if __name__ == '__main__':
    main()
