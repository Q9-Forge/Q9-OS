"""Stage and install the ARM64 system's managed disk commands."""
from pathlib import Path
import json
import shutil
import sys

DISK_COMMANDS = ('q9sh', 'version', 'uptime', 'echo', 'sleep', 'dir', 'pwd', 'dump', 'ident', 'tmode', 'del', 'load', 'link', 'unlink', 'makdir', 'deldir', 'date', 'mfree', 'mdir', 'procs', 'fault', 'reboot', 'halt', 'probe', 'spin')

PI_DISK_COMMANDS = DISK_COMMANDS + ('update', 'usbstat', 'sdinfo', 'usbinstall', 'display', 'window', 'wgfx', 'gfxbench', 'play','merge','gplist')


def stage(build, names=DISK_COMMANDS, procedures=None):
    procedures = procedures or {}
    names = tuple(names)
    if set(names).intersection(procedures):
        raise ValueError("Duplicate command and procedure")
    build = Path(build)
    image = build / 'rootfs'
    for folder, manifest, entries in [('CMDS', 'commands.json', names),
                                      ('SCRIPTS', 'scripts.json', procedures)]:
        dest = image / 'DD' / folder
        dest.mkdir(parents=True, exist_ok=True)
        previous = image / manifest
        if previous.is_file():
            for name in set(json.loads(previous.read_text())) - set(entries):
                (dest / name).unlink(missing_ok=True)
        for name in entries:
            if folder == 'SCRIPTS':
                (dest / name).write_bytes(procedures[name])
            else:
                shutil.copyfile(build / 'modules' / (name + '.mod'), dest / name)
            (dest / name).chmod(0o755)
        previous.write_text(json.dumps(list(entries), indent=2) + '\n')
    shutil.copyfile(build / 'modules/init.mod', image / 'DD/init.mod')


def install(build, share):
    image = Path(build) / 'rootfs'
    for folder, manifest in [('CMDS','commands.json'), ('SCRIPTS','scripts.json')]:
        destination = Path(share) / 'DD' / folder
        destination.mkdir(parents=True, exist_ok=True)
        for name in json.loads((image / manifest).read_text()):
            shutil.copyfile(image / 'DD' / folder / name, destination / name)
            (destination / name).chmod(0o755)
    shutil.copyfile(image / 'DD/init.mod', Path(share) / 'DD/init.mod')
    bootfile = Path(build) / 'q9boot'
    if bootfile.is_file():
        shutil.copyfile(bootfile, Path(share) / 'DD/q9boot')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('usage: system_image.py BUILD_DIRECTORY SHARE_DIRECTORY')
    install(sys.argv[1], sys.argv[2])
