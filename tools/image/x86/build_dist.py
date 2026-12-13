"""Stage a PC distribution from the USB build and existing game packages."""
import json
import os
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(root/'cmds/x86'))
from private import build, tools

def stage(out):
    dist = out/'dist'
    games = Path(os.getenv('Q9_GAMES_ROOT', root.parent/'Q9-Games')).resolve()
    native = root/'kernel/kernel_arm64/pi400/native/windows'
    fonts = root/'driver/video/winman/fonts'
    for name in ('CMDS','GAMES','SCRIPTS','SYS/FONTS'):
        (dist/name).mkdir(parents=True, exist_ok=True)

    def link(src, dst):
        if not src.is_file():
            raise FileNotFoundError(src)
        target = dist/dst
        if target.is_symlink() and target.readlink() == src:
            return
        target.symlink_to(src)

    commands = json.loads((tools/'common/commands.json').read_text())
    for name in [*commands,'q9sh','login','tsmon','merge','diskinfo','q9format','ddsync']:
        link(out/'cmds'/name,'CMDS/'+name)
    link(out/'cfg/reboot','CMDS/reboot')
    link(out/'q9boot','q9boot')
    for name in ('window','display','gplist'):
        build(name,[root/f'kernel/kernel_arm64/programs/{name}.c'],out,dist/'CMDS',
              ['-include','programs/user.h'],native=True)
    for name in ('iniz','deiniz'):
        build(name,[root/'cmds/common/devinit.c'],out,dist/'CMDS',
              ['-DDEINIT='+str(int(name=='deiniz'))],native=True)
    subprocess.run([sys.executable,games/'x86.py',out,dist/'CMDS'],check=True)
    # Keep only links to the currently selected game package in the stage.
    # The serial updater never deletes files on the destination.
    for previous in (dist/'GAMES').iterdir():
        if previous.is_symlink():
            previous.unlink()
    for game in (games/'build/DD/GAMES').iterdir():
        if game.suffix in ('.agi','.z3'):
            link(game,'GAMES/'+game.name)
    menu = ['echo Q9 games', 'echo Type the interpreter followed by a game name']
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
        target.write_bytes(('\r'.join((native/name).read_text().splitlines())+'\r').encode())
    for group,name in enumerate(('console','jet','plex','vt323'),200):
        link(fonts/(name+'.fnt'),'SYS/FONTS/'+name+'.fnt')
        (dist/'SCRIPTS'/('f'+name)).write_bytes(
            f'merge /dd/SYS/FONTS/{name}.fnt\rdisplay 1b 3a {group:02x} 00\r'.encode())
    (dist/'startup').write_bytes(b'merge /dd/SYS/FONTS/console.fnt >/term\rlist /dd/SYS/motd\rdate\rq9sh <>>>/t0 &\r')
    (dist/'SYS/motd').write_bytes(b'Q9-OS/x86   /dd SATA    /ram recovery    /term PC    /t0 COM1\r')
    (dist/'SYS/q9ready').write_bytes(b'Q9ROOT1\r')

if __name__ == '__main__':
    stage(Path(sys.argv[1]).resolve())
