"""Stage and install the ARM64 system's managed disk commands."""
from pathlib import Path
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools/image/common'))
import rootfs
from distribution import APPLICATIONS
sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools'))
from q9build.session_programs import PROGRAMS as SESSIONS

# Command ID and disk installation order. Dictionary order preserves the
# resident module layout. Extra Q9-Tools commands come from its manifest.
BASE_PROGRAMS = {
    'q9sh': (0, 0),
    'version': (2, 1),
    'mfree': (3, 17),
    'mdir': (4, 18),
    'procs': (5, 19),
    'uptime': (6, 2),
    'echo': (7, 3),
    'sleep': (8, 4),
    'fault': (9, 20),
    'reboot': (10, 21),
    'halt': (11, 22),
    'probe': (12, 23),
    'spin': (13, 24),
    'dump': (14, 7),
    'ident': (15, 8),
    'tmode': (19, 9),
    'dir': (21, 5),
    'pwd': (22, 6),
    'del': (23, 10),
    'load': (27, 11),
    'link': (28, 12),
    'unlink': (29, 13),
    'makdir': (30, 14),
    'deldir': (31, 15),
    'date': (32, 16),
}
PI_PROGRAMS = {
    'update': (33, 0),
    'usbstat': (34, 1),
    'sdinfo': (35, 2),
    'ddsync': (36, 3),
    'wgfx': (39, 6),
    'gfxbench': (40, 7),
    'merge': (42, 10),
}

# The IDs leave room for further applications, which count up from 45.
for index, name in enumerate(SESSIONS):
    PI_PROGRAMS[name] = (90+index, 90+index)

# Preserve existing ARM command IDs and disk order independently of the
# shared application selection. New applications need no port registration.
_application_ids = {'display': (37,4), 'window': (38,5), 'play': (41,8),
                    'volume': (44,9), 'gplist': (43,11)}
for index, name in enumerate(APPLICATIONS):
    PI_PROGRAMS[name] = _application_ids.get(name, (45+index,12+index))


def disk_order(profile):
    return tuple(sorted(profile, key=lambda name: profile[name][1]))


DISK_COMMANDS = disk_order(BASE_PROGRAMS)
PI_DISK_COMMANDS = DISK_COMMANDS + disk_order(PI_PROGRAMS)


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
