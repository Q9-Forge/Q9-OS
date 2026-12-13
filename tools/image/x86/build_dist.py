"""Stage a PC distribution from the USB build and existing game packages."""
import json
import os
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(root/'cmds/x86'))
from private import build, tools
sys.path.insert(0, str(root/'tools/image/common'))
from cursors import install_cursors, cursor_startup
from procedures import WINDOW_SCRIPTS, procedure, select_font

def stage(out):
    dist = out/'dist'
    games = Path(os.getenv('Q9_GAMES_ROOT', root.parent/'Q9-Games')).resolve()
    sys.path.insert(0, str(games))
    from wildbits import themes
    from game_scripts import allgames
    # Resolve the same pinned procedures as the Pi distributor before staging.
    theme_files = list(themes())
    fonts = root/'driver/video/winman/fonts'
    for name in ('CMDS','GAMES','SCRIPTS','SYS/FONTS'):
        (dist/name).mkdir(parents=True, exist_ok=True)

    def link(src, dst):
        if not src.is_file():
            raise FileNotFoundError(src)
        target = dist/dst
        if target.is_symlink() and target.readlink() == src:
            return
        # Older builds generated iniz/deiniz directly in the staging tree.
        # Replace those artifacts and stale links without following the link.
        if target.is_symlink() or (dst in ('CMDS/iniz','CMDS/deiniz') and target.is_file()):
            target.unlink()
        target.symlink_to(src)

    sys.path.insert(0, str(tools/'common'))
    from q9_commands import commands
    for name in [*commands(native=False),'q9sh','login','tsmon','merge','diskinfo','q9format','ddsync']:
        link(out/'cmds'/name,'CMDS/'+name)
    link(out/'cfg/reboot','CMDS/reboot')
    link(out/'q9boot','q9boot')
    for name in ('window','display','gplist','play','volume'):
        build(name,[tools.parent/f'SYSTEM/{name}/{name}.c'],out,dist/'CMDS',native=True)
    subprocess.run([sys.executable,games/'x86.py',out,dist/'CMDS'],check=True)
    # Keep only links to the currently selected game package in the stage.
    # The serial updater never deletes files on the destination.
    for previous in (dist/'GAMES').iterdir():
        if previous.is_symlink():
            previous.unlink()
    entries = []
    for game in sorted((games/'build/DD/GAMES').iterdir()):
        if game.suffix in ('.agi','.z3'):
            link(game,'GAMES/'+game.name)
            entries.append(('GAMES/'+game.name, None))
    script = allgames(entries, wildcard=False)
    if len(entries) + 2 > 4:
        (dist/'SYS/gamewins').write_bytes(b''.join(
            (out/'cfg'/f'w{unit}').read_bytes() for unit in range(5, len(entries)+3)))
    (dist/'SCRIPTS/allgames').write_bytes(script)
    (dist/'SCRIPTS/gamestack').write_bytes(
        f'window /w1 cascade\rwindow /w{len(entries)+1} select\r'.encode('ascii'))
    menu = ['echo Q9 games', 'echo allgames   Launch every game in a window', 'echo Type the interpreter followed by a game name']
    for extension, interpreter in [('agi','agi'), ('z3','zmachine')]:
        titles = sorted(p.stem for p in (dist/'GAMES').glob('*.'+extension))
        for pos in range(0,len(titles),6):
            menu.append('echo ' + interpreter.ljust(11) + ' '.join(titles[pos:pos+6]))
    menu += ['echo Window demos   wgrid wstack wdraw', 'echo Press Ctrl-Q to leave AGI']
    (dist/'SCRIPTS/games').write_bytes(('\r'.join(menu)+'\r').encode('ascii'))
    for name in 'wgrid wstack w40 w80 w128 whoriz wvert wcolors wreset wdraw wscroll wplot wover'.split():
        target = dist/'SCRIPTS'/name
        if target.is_symlink():
            target.unlink()
        target.write_bytes(procedure(WINDOW_SCRIPTS/name))
    for relative, data in theme_files:
        target = dist/relative
        if target.is_symlink():
            target.unlink()
        target.write_bytes(data)
    for group,name in enumerate(('console','jet','plex','vt323'),200):
        link(fonts/(name+'.fnt'),'SYS/FONTS/'+name+'.fnt')
        (dist/'SCRIPTS'/('f'+name)).write_bytes(select_font(name,group))
    install_cursors(dist/'SYS')
    (dist/'startup').write_bytes(b'merge /dd/SYS/FONTS/console.fnt >/term\r' + cursor_startup() + b'list /dd/SYS/motd\rdate\rq9sh <>>>/t0 &\r')
    (dist/'SYS/motd').write_bytes(b'Q9-OS/x86   /dd SATA    /ram recovery    /term PC    /t0 COM1\r')
    (dist/'SYS/q9ready').write_bytes(b'Q9ROOT1\r')

if __name__ == '__main__':
    stage(Path(sys.argv[1]).resolve())
