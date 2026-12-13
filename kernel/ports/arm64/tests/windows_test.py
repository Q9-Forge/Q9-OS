"""Run the compositor and Pi renderer against an instrumented host framebuffer."""
from pathlib import Path
import os, subprocess, sys, tempfile
here=Path(__file__).resolve().parents[1]
tools=Path(os.environ.get('Q9_TOOLS_ROOT',here.parents[3]/'Q9-Tools')).resolve()
drivers=here.parents[2]/'driver'
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'windows'
    subprocess.run([os.getenv('Q9A_HOST_CC','cc'),'-std=c11','-O2','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-I'+str(here),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-I'+str(here.parents[2]/'lib/q9rt/native'),'-I'+str(tools/'SYSTEM'),here/'tests/usb/windows_test.c',
        drivers/'video/pi400/framebuffer.c',drivers/'usb/host/keyboard.c',drivers/'usb/host/bus.c',
        '-o',exe],check=True)
    scripts=here.parents[2]/'tools/image/common/windows'
    staged=Path(sys.argv[1])/'rootfs/DD/SCRIPTS' if len(sys.argv)>1 else scripts
    names=sorted(p.name for p in scripts.glob('w*'))
    names.remove('wreset')
    fonts = staged.parent/'SYS/FONTS' if len(sys.argv)>1 else drivers/'video/winman/fonts'
    subprocess.run([exe,*(fonts/(name+'.fnt') for name in ('console','jet','plex','vt323')),*(staged/n for n in names+['wreset'])],check=True)
