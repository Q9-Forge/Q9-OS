"""Run the compositor and Pi renderer against an instrumented host framebuffer."""
from pathlib import Path
import os, subprocess, sys, tempfile
tests=Path(__file__).resolve().parent
repo=tests.parents[3]
tools=Path(os.environ.get('Q9_TOOLS_ROOT',repo.parent/'Q9-Tools')).resolve()
drivers=repo/'driver'
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'windows'
    subprocess.run([os.getenv('Q9A_HOST_CC','cc'),'-std=c11','-O2','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-I'+str(repo/'kernel/ports/arm64'),'-I'+str(repo/'kernel'/'native'),'-I'+str(repo/'kernel'/'core'),'-I'+str(repo/'lib/q9rt/paramblock'),'-I'+str(repo/'include'),'-I'+str(tools/'SYSTEM'),tests/'windows_test.c',
        drivers/'video/bcm/framebuffer.c',drivers/'input/hid.c',drivers/'usb/host/bus.c',
        repo/'manager/bluetooth/hog_input.c',
        repo/'lib/terminal/vt.c',
        '-o',exe],check=True)
    scripts=repo/'tools/image/common/windows'
    staged=Path(sys.argv[1])/'rootfs/DD/SCRIPTS' if len(sys.argv)>1 else scripts
    names=sorted(p.name for p in scripts.glob('w*'))
    names.remove('wreset')
    for switch in ('wansi','wnoansi'): names.remove(switch) # act on the caller's window, see ansi_test.h
    fonts = staged.parent/'SYS/FONTS' if len(sys.argv)>1 else drivers/'video/winman/fonts'
    subprocess.run([exe,*(fonts/(name+'.fnt') for name in ('console','jet','plex','vt323')),*(staged/n for n in names+['wreset'])],check=True)
