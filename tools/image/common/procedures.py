"""OS-9 procedure files use CR records on every target."""
from pathlib import Path

WINDOW_SCRIPTS = Path(__file__).resolve().parent / 'windows'


def procedure(script):
    lines = script.read_text(encoding='ascii').splitlines()
    return b''.join(line.encode('ascii') + b'\r' for line in lines)


def select_font(name, group):
    return (f'merge /dd/SYS/FONTS/{name}.fnt\r'
            f'display 1b 3a {group:02x} 00\r').encode('ascii')
