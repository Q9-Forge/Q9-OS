"""Stage the shared graphical distribution with PC binaries and SATA boot files."""
import os
from pathlib import Path
import subprocess
import sys

from private_program import build, root, tools
games = Path(os.getenv('Q9_GAMES_ROOT', root.parent/'Q9-Games')).resolve()
sys.path[:0] = [str(root/'tools/image/common'), str(tools/'common'), str(games)]
from q9_commands import commands as catalog, programs as sources
from distribution import APPLICATIONS, PC_FILES, PC_STARTUP, SHARED, expand, desktop, manifest, stage as publish
from verify_distribution import read_stage, verify_collection


def graphics(out, programs):
    for name, source in sources('graphical').items():
        build(name, [tools.parent/source], out, programs, native=True)


def stage(out):
    from game_package import GAME_COMMANDS, package
    dist = out/'dist'
    names = (*expand('x86', 'commands', tools=catalog(native=False), pc=sources('pc'),
                     shared=SHARED, graphics=APPLICATIONS), *GAME_COMMANDS)
    collection = list(package(names))
    programs = out/'dist-commands'
    graphics(out, programs)
    subprocess.run([sys.executable, games/'x86.py', out, programs], check=True)

    def binary(name):
        if name in APPLICATIONS or name in GAME_COMMANDS:
            return programs/name
        return out/'cmds'/name

    files = manifest(
        (('CMDS/'+name, binary(name)) for name in names),
        desktop(names, after=PC_STARTUP).items(),
        collection,
        [('SYS/motd', PC_FILES['SYS/motd'])],
        boot=[('q9boot', out/'q9boot'), ('SYS/q9ready', PC_FILES['SYS/q9ready'])])
    # Migrate staging trees created before the managed file index.
    if not (out/'distribution.json').exists():
        (dist/'SYS/gamewins').unlink(missing_ok=True)
        for game in (dist/'GAMES').glob('*'):
            if game.is_symlink():
                game.unlink()
    publish(dist, files, link=True)
    verify_collection("pc", read_stage(dist), collection)


if __name__ == '__main__':
    stage(Path(sys.argv[1]).resolve())
