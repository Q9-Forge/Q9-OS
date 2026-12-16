#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         write_volume.py
# Description:  Writes a /dd tree as the RBF boot volume into an ESP32 flash image: the boot stream
#               Q9Boot gets its aligned place (flash_layout.boot_volume), every other file and
#               folder of the tree is added below the root (commands in CMDS executable). The
#               volume goes to flash_layout.VOLUME_OFFSET of a copy of the base flash image.
#               Usage: write_volume.py <base flash> <dd tree with Q9Boot> <output flash>
#               Used by tools/image/esp32/mk_full_image.sh and the SDK BSP XTENSA/LX6/ESP32.
# Owner:        afoe / cla
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-16| 0.10| Initial version, taken out of mk_full_image.sh                           | cla
#---------+-----+--------------------------------------------------------------------------+------
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / 'kernel' / 'ports' / 'esp32'))
sys.path.insert(0, str(HERE.parent / 'common'))
from flash_layout import VOLUME_OFFSET, boot_volume   # noqa: E402

BOOT_STREAM = 'Q9Boot'
MAX_NAME = 28                       # longest RBF file name in bytes
ATTR_EXECUTABLE = 0x2d              # read and execute for owner and public
ATTR_FILE = 0x3f                    # read, write and execute for owner and public


#--------------------------------------------------------------------------------------------------
# Function:     populate
# Description:  Add the files and folders of a host folder below an RBF folder, recursively.
# Parameter:    disk    volume from flash_layout.boot_volume
#               folder  host folder
#               parent  file descriptor of the RBF folder
#               root    host folder of the /dd root
# Return:       None
#--------------------------------------------------------------------------------------------------
def populate(disk, folder, parent, root):
    for path in sorted(folder.iterdir()):
        if folder == root and path.name == BOOT_STREAM:
            continue
        if len(path.name.encode('ascii')) > MAX_NAME:
            raise ValueError(f'RBF name too long: {path}')
        if path.is_dir():
            populate(disk, path, disk.mkdir(parent, path.name), root)
        else:
            attr = ATTR_EXECUTABLE if folder == root / 'CMDS' else ATTR_FILE
            disk.add_file(parent, path.name, path.read_bytes(), att=attr)


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Build the volume from the tree and write the flash image.
# Parameter:    none (command line)
# Return:       int     exit code
#--------------------------------------------------------------------------------------------------
def main():
    if len(sys.argv) != 4:
        print('usage: write_volume.py <base flash> <dd tree with Q9Boot> <output flash>', file=sys.stderr)
        return 2
    base, root, output = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    disk = boot_volume((root / BOOT_STREAM).read_bytes())
    populate(disk, root, disk.root_fd, root)
    flash = bytearray(base.read_bytes())
    flash[VOLUME_OFFSET:VOLUME_OFFSET + len(disk.img)] = disk.img
    output.write_bytes(flash)
    return 0


if __name__ == '__main__':
    sys.exit(main())
