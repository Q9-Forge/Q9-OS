"""Stage and install the ARM64 system's managed disk commands."""
from pathlib import Path
import json
import shutil
import sys

DISK_COMMANDS = ('version', 'uptime', 'echo', 'sleep', 'dir', 'pwd', 'dump', 'ident', 'tmode', 'del', 'load', 'link', 'unlink', 'makdir', 'deldir', 'date')


def stage(build):
    build = Path(build)
    image = build / 'rootfs'
    commands = image / 'DD/CMDS'
    commands.mkdir(parents=True, exist_ok=True)
    for name in DISK_COMMANDS:
        shutil.copyfile(build / 'modules' / (name + '.mod'), commands / name)
        (commands / name).chmod(0o755)
    shutil.copyfile(build / 'modules/init.mod', image / 'DD/init.mod')
    (image / 'commands.json').write_text(json.dumps(list(DISK_COMMANDS), indent=2) + '\n')


def install(build, share):
    image = Path(build) / 'rootfs'
    destination = Path(share) / 'DD/CMDS'
    destination.mkdir(parents=True, exist_ok=True)
    for name in DISK_COMMANDS:
        shutil.copyfile(image / 'DD/CMDS' / name, destination / name)
        (destination / name).chmod(0o755)
    shutil.copyfile(image / 'DD/init.mod', Path(share) / 'DD/init.mod')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('usage: system_image.py BUILD_DIRECTORY SHARE_DIRECTORY')
    install(sys.argv[1], sys.argv[2])
