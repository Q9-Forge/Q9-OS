#-------------------------------------------------------------------------------------------------
# File:         keymaps.py
#
# Description:  Build the keyboard layout records for /dd/SYS/KEYMAPS from the text sources in
#               driver/usb/keymaps. The record layout is struct q9_keymap in include/q9keymap.h.
# Owner:        cla / afoe
# Version:      0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-29| 0.10| Initial version                                                          | cla
# 26-12-30| 0.20| Latin-1 characters and the euro sign                                     | cla
#---------+-----+--------------------------------------------------------------------------+------
"""Encode the text keyboard layouts as q9_keymap records."""
from pathlib import Path
import re
import sys

SOURCES = Path(__file__).resolve().parents[3]/'driver/usb/keymaps'
MAGIC = b'Q9KM'
VERSION = 1
KEYS = 104                       # Q9_KEYMAP_KEYS
NAME = 8                         # Q9_KEYMAP_NAME
ALTGR = 0x01                     # Q9_KEYMAP_ALTGR
EURO = 0x80                      # Q9_KEYMAP_EURO
SIZE = 8 + NAME + 3*KEYS + KEYS//8
# Usages a layout may assign, see q9_keymap_assignable()
ASSIGNABLE = set(range(4, 40)) | set(range(45, 57)) | {100}


#-------------------------------------------------------------------------------------------------
# Function:     character
# Description:  Decode one character field of a layout line.
# Parameter:    str field                        one character, 0xNN or --
#               str where                        file and line for error messages
# Return:       int                              byte value, 0 for no character
#                                                (ASCII, Latin-1, or EURO, see q9keymap.h)
#-------------------------------------------------------------------------------------------------
def character(field, where):
    if field == '--':
        return 0
    if re.fullmatch(r'0x[0-9a-fA-F]{2}', field):
        value = int(field, 16)
    elif len(field) == 1 and (' ' < field <= '~' or '\xa0' < field <= '\xff'):
        value = ord(field)
    elif field == '€':
        value = EURO
    else:
        raise ValueError(f'{where}: invalid character {field!r}')
    if not value:
        raise ValueError(f'{where}: use -- for no character')
    return value


#-------------------------------------------------------------------------------------------------
# Function:     encode
# Description:  Convert one text layout into a q9_keymap record.
# Parameter:    Path path                        layout source
# Return:       (str, bytes)                     layout name and record
#-------------------------------------------------------------------------------------------------
def encode(path):
    name, flags, seen = None, 0, set()
    layers = [bytearray(KEYS) for _ in range(3)]
    caps = bytearray(KEYS//8)
    for number, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        where = f'{path.name}:{number}'
        fields = line.split()
        if not fields or fields[0].startswith('#'):
            continue
        if fields[0] == 'name' and len(fields) == 2:
            name = fields[1]
            if not re.fullmatch(r'[a-z0-9_-]{1,8}', name):
                raise ValueError(f'{where}: invalid layout name')
            continue
        if fields[0] == 'altgr' and len(fields) == 2 and fields[1] in ('yes', 'no'):
            flags = ALTGR if fields[1] == 'yes' else 0
            continue
        if len(fields) not in (4, 5) or not fields[0].isdigit() or (len(fields) == 5 and fields[4] != 'caps'):
            raise ValueError(f'{where}: expected usage plain shift altgr [caps]')
        usage = int(fields[0])
        if usage not in ASSIGNABLE or usage in seen:
            raise ValueError(f'{where}: usage {usage} is not assignable or repeated')
        seen.add(usage)
        for layer, field in zip(layers, fields[1:4]):
            layer[usage] = character(field, where)
        if len(fields) == 5:
            caps[usage//8] |= 1 << (usage % 8)
    if not name:
        raise ValueError(f'{path.name}: missing name line')
    record = MAGIC + bytes([VERSION, flags, 0, 0]) + name.encode().ljust(NAME, b'\0')
    record += b''.join(bytes(layer) for layer in layers) + bytes(caps)
    assert len(record) == SIZE
    return name, record


#-------------------------------------------------------------------------------------------------
# Function:     keymap_files
# Description:  Encode every layout source. US is built into the drivers and has no file.
# Parameter:    -
# Return:       dict                             file name -> record
#-------------------------------------------------------------------------------------------------
def keymap_files():
    files = {}
    for path in sorted(SOURCES.glob('*.txt')):
        name, record = encode(path)
        if name != path.stem or name == 'us' or name in files:
            raise ValueError(f'{path.name}: name must match the file and must not be us')
        files[name] = record
    return files


if __name__ == '__main__':
    # Write the records to a directory, for host tests and manual installation.
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for file, record in keymap_files().items():
        (out/file).write_bytes(record)
        print(out/file, len(record))
