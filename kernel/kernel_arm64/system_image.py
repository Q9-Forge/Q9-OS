"""Stage and install the ARM64 system's managed disk commands."""
from pathlib import Path
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools/image/common'))
import rootfs

DISK_COMMANDS = ('q9sh', 'version', 'uptime', 'echo', 'sleep', 'dir', 'pwd', 'dump', 'ident', 'tmode', 'del', 'load', 'link', 'unlink', 'makdir', 'deldir', 'date', 'mfree', 'mdir', 'procs', 'fault', 'reboot', 'halt', 'probe', 'spin')

PI_DISK_COMMANDS = DISK_COMMANDS + ('update', 'usbstat', 'sdinfo', 'usbinstall', 'display', 'window', 'wgfx', 'gfxbench', 'play','volume','merge','gplist')


def stage(build, names=DISK_COMMANDS, procedures=None):
    build = Path(build)
    image = build/'rootfs'
    rootfs.stage(build, names, procedures or {})
    shutil.copyfile(build/'modules/init.mod', image/'DD/init.mod')


def install(build, share):
    image = Path(build)/'rootfs'
    rootfs.install(build, share, scripts=True)
    shutil.copyfile(image / 'DD/init.mod', Path(share) / 'DD/init.mod')
    bootfile = Path(build) / 'q9boot'
    if bootfile.is_file():
        shutil.copyfile(bootfile, Path(share) / 'DD/q9boot')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('usage: system_image.py BUILD_DIRECTORY SHARE_DIRECTORY')
    install(sys.argv[1], sys.argv[2])
