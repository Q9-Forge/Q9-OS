"""OS-9 procedure files use CR records on every target."""
from pathlib import Path
import re
import struct

WINDOW_SCRIPTS = Path(__file__).resolve().parent / 'windows'


def procedure(script):
    lines = script.read_text(encoding='ascii').splitlines()
    return b''.join(line.encode('ascii') + b'\r' for line in lines)


def select_font(name, group):
    return (f'merge /dd/SYS/FONTS/{name}.fnt\r'
            f'display 1b 3a {group:02x} 00\r').encode('ascii')


def font_group(font):
    """Require a complete family of three GPLoad records and no selection code."""
    data = font.read_bytes()
    group = data[2] if len(data) >= 3 else 0
    pos = 0
    glyphs = 0
    for slot, (width, height) in enumerate(((8, 16), (12, 32), (24, 32)), 1):
        cell = height * (width // 4)
        # Fonts with 256 slots fit GPLoad. Unicode letters need the 32-bit GPLoadX.
        size = struct.unpack_from('>I', data, pos+9)[0] if data[pos+1:pos+2] == b'\x6e' and len(data) >= pos+13 else 0
        extended = struct.pack('>5B2HI', 27, 0x6e, group, slot, 0x85, width, height, size)
        plain = struct.pack('>5B3H', 27, 0x2b, group, slot, 0x85, width, height, 256 * cell)
        header, size = (extended, size) if size else (plain, 256 * cell)
        glyphs = glyphs or size // cell
        if not group or not data.startswith(header, pos) or glyphs < 256 or size != glyphs * cell:
            raise ValueError('Invalid GPLoad header in ' + font.name)
        pos += len(header) + size
    if pos != len(data):
        raise ValueError('Truncated font or trailing display commands in ' + font.name)
    return group


def window_package(font_dir, commands):
    """Collect window procedures and validate the font inventory."""
    scripts = {}
    groups = {}
    fonts = sorted(font_dir.glob('*.fnt'))
    for font in fonts:
        if not re.fullmatch(r'[a-z][a-z0-9]{0,22}', font.stem):
            raise ValueError('Invalid font name ' + font.name)
        group = font_group(font)
        if group in groups:
            raise ValueError(f'Duplicate GP group {group} in {font.name} and {groups[group]}')
        groups[group] = font.name
        scripts['f'+font.stem] = select_font(font.stem, group)
    if 'console.fnt' not in groups.values():
        raise ValueError('Missing console.fnt')
    for path in sorted(WINDOW_SCRIPTS.glob('w*')):
        if not re.fullmatch(r'w[a-z0-9]{1,23}', path.name):
            raise ValueError('Invalid procedure name ' + path.name)
        scripts[path.name] = procedure(path)
    collisions = set(scripts).intersection(commands)
    if collisions:
        raise ValueError('Command and procedure share a name: ' + ', '.join(sorted(collisions)))
    return fonts, scripts


def startup(*, font=True, cursors=True, serial=True, before=b'', after=b''):
    """Compose root startup with CR records, leaving board messages to the caller."""
    from cursors import cursor_startup
    records = [before]
    if font:
        records.append(b'merge /dd/SYS/FONTS/console.fnt >/term\r')
    if cursors:
        records.append(cursor_startup())
    records.append(after)
    if serial:
        records.append(b'q9sh <>>>/t0 &\r')
    if any(b'\n' in data or (data and not data.endswith(b'\r')) for data in records):
        raise ValueError('Startup requires CR-terminated records')
    return b''.join(records)


def module_loads(files):
    return b''.join(f'load -d /dd/{path}\r'.encode('ascii')
                    for path in files if path.startswith('MODULES/'))
