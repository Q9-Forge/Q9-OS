"""Stage the shared graphical distribution with PC binaries and SATA boot files."""
import os
from pathlib import Path
import subprocess
import sys

from private_program import build, root, tools
games = Path(os.getenv('Q9_GAMES_ROOT', root.parent/'Q9-Games')).resolve()
sys.path[:0] = [str(root/'tools/image/common'), str(tools/'common'), str(games)]
from q9_commands import commands as catalog
from distribution import APPLICATIONS, PC_ONLY, commands, desktop, manifest, stage as publish
from game_package import INTERPRETERS, package


def stage(out):
    dist = out/'dist'
    names = (*commands(catalog(native=False), extra=PC_ONLY), *INTERPRETERS)
    collection = list(package(names))
    programs = out/'dist-commands'
    for name in APPLICATIONS:
        build(name, [tools.parent/f'SYSTEM/{name}/{name}.c'], out, programs, native=True)
    subprocess.run([sys.executable, games/'x86.py', out, programs], check=True)

    def binary(name):
        if name in APPLICATIONS or name in INTERPRETERS:
            return programs/name
        return out/('cfg' if name=='reboot' else 'cmds')/name

    files = manifest(
        (('CMDS/'+name, binary(name)) for name in names),
        desktop(names, after=b'list /dd/SYS/motd\rdate\r').items(),
        collection,
        [('SYS/motd', b'Q9-OS/x86   /dd SATA    /ram recovery    /term PC    /t0 COM1\r')],
        boot=[('q9boot', out/'q9boot'), ('SYS/q9ready', b'Q9ROOT1\r')])
    # Migrate staging trees created before the managed file index.
    if not (out/'distribution.json').exists():
        (dist/'SYS/gamewins').unlink(missing_ok=True)
        for game in (dist/'GAMES').glob('*'):
            if game.is_symlink():
                game.unlink()
    publish(dist, files, link=True)


if __name__ == '__main__':
    stage(Path(sys.argv[1]).resolve())
