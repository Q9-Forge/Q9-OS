"""Regenerate a display stream with Pillow. Builds use the checked-in .fnt files.

Usage: python3 make_console_font.py path/to/font.ttf
       python3 make_console_font.py --refresh-extended
       python3 make_console_font.py --add-1080p path/to/font.ttf
       python3 make_console_font.py --add-4k path/to/font.ttf
Set NITROS9_ROOT to the NitrOS-9 checkout for the extended WildBits glyphs.
Sources under https://raw.githubusercontent.com/
  adobe-fonts/source-code-pro/release/TTF/SourceCodePro-Medium.ttf
  google/fonts/main/ofl/ibmplexmono/IBMPlexMono-SemiBold.ttf
  google/fonts/main/ofl/jetbrainsmono/JetBrainsMono[wght].ttf
  google/fonts/main/ofl/vt323/VT323-Regular.ttf
"""
from hashlib import sha256
from pathlib import Path
import os
import re
import subprocess
import struct
import sys
from PIL import Image, ImageDraw, ImageFont

# File stem, GPLoad group, source cell height and baseline at 120 ppem.
faces = {
    'f9dbc746f60c83f5cb1503b19f90729d8195cab6bb67f2b861d4eb257ed86536': ('console', 200, 144, 109),
    '48715a42ec242c21e9f02692891e147d022299a52e48d5e413e1a942193ffeda': ('jet', 201, 144, 113),
    'd3c38e55c78f5b0f28009fddba4834ec503278936a5986032424c9bd2d23aa46': ('plex', 202, 144, 111),
    'cf4de751ada78ceac033dbe16a687742939995b77bc2a052ae17a4957958594d': ('vt323', 203, 120, 92),
}
# Keep all WildBits slots outside printable ASCII, including control pictures.
def banner_font():
    repo = Path(os.getenv("NITROS9_ROOT", Path(__file__).resolve().parents[6]/"coco-shelf/nitros9"))
    pin = "bac9811b4e937f130d8aa30a2b8e453a3dcdc8fb"
    data = subprocess.check_output(["git", "-C", repo, "show",
                                    pin+":level1/wildbits/sys/fonts/bannerfont.asm"])
    rows = dict(re.findall(rb"^L([0-9A-F]{4}) +fcb +([$,0-9A-F]+)", data, re.M))
    glyphs = [bytes.fromhex(rows[b"%04X" % (8*i)].replace(b"$", b"").replace(b",", b"").decode())
              for i in range(256)]
    if any(len(g) != 8 for g in glyphs):
        raise ValueError("Invalid WildBits font")
    return glyphs


def ascii_glyph(code, width, height, ink_limit=20):
    image = Image.new('L', (advance, cell))
    ImageDraw.Draw(image).text((0, baseline), chr(code), font=font, fill=255, anchor='ls')
    ink = min(width, ink_limit)
    sample = image.resize((ink, height), Image.Resampling.LANCZOS)
    image = Image.new('L', (width, height))
    image.paste(sample, ((width - ink) // 2, 0))
    for y in range(height):
        yield sum(min(3, (image.getpixel((x, y)) + 42) // 80) << (2*x) for x in range(width))


legacy_sizes = ((8, 16), (12, 32), (24, 32))
sizes = legacy_sizes + ((15, 22), (24, 45))


def load_header(group, slot, width, height, length):
    if length > 65535:
        return struct.pack('>5B2HI', 27, 0x6e, group, slot, 0x85, width, height, length)
    return struct.pack('>5B3H', 27, 0x2b, group, slot, 0x85, width, height, length)


def build(name, group, refresh=False, add_hd=False):
    path = Path(__file__).with_name(name + '.fnt')
    old = path.read_bytes() if refresh or add_hd else None
    pos = 0
    out = bytearray()
    for slot, (width, height) in enumerate(sizes, 1):
        stride = (width + 3) // 4
        size = stride * height
        header = load_header(group, slot, width, height, 256 * size)
        if refresh or (add_hd and slot <= len(legacy_sizes)):
            length_bytes = 4 if old[pos + 1] == 0x6e else 2
            length = int.from_bytes(old[pos + 9:pos + 9 + length_bytes], 'big')
            if length not in (95 * size, 256 * size):
                raise ValueError(path)
            old_header = load_header(group, slot, width, height, length)
            if not old.startswith(old_header, pos):
                raise ValueError(path)
            start = pos + len(old_header)
            end = start + length
            if add_hd:
                out += old[pos:end]
                pos = end
                continue
            if length == 256 * size:
                start += 32 * size
            pos = end
        out += header
        for code, glyph in enumerate(banner):
            if 32 <= code <= 126:
                if refresh:
                    offset = start + (code-32)*size
                    out += old[offset:offset+size]
                    continue
                rows = ascii_glyph(code, width, height)
            else:
                rows = (sum(3 << (2*x) for x in range(width)
                            if glyph[y*8//height] & (128 >> (x*8//width))) for y in range(height))
            for bits in rows:
                out += bits.to_bytes(stride, 'little')
    if refresh and pos != len(old):
        raise ValueError(path)
    path.write_bytes(out)


def add_4k(name, group):
    """Append the native UHD grid font, preserving all existing slots."""
    path = Path(__file__).with_name(name + '.fnt')
    old = path.read_bytes()
    pos = 0
    previous = None
    while pos < len(old):
        header_size = 13 if old[pos + 1] == 0x6e else 11
        slot = old[pos + 3]
        length = int.from_bytes(old[pos + 9:pos + header_size], 'big')
        end = pos + header_size + length
        if slot == 5:
            previous = old[pos + header_size:end]
        if slot == 6:
            old = old[:pos]
            break
        pos = end
    if previous is None or len(previous) != 24 * 45 * 256 // 4:
        raise ValueError(f'Missing full glyph set in slot 5 of {path}')
    width, height = 30, 45
    stride = (width + 3) // 4
    out = bytearray(load_header(group, 6, width, height, 256 * stride * height))
    for code in range(256):
        if 32 <= code <= 126:
            rows = ascii_glyph(code, width, height, 25)
        else:
            # Extend the companion 24×45 font's existing non-ASCII glyphs.
            start = code * height * 6
            def old_rows():
                for y in range(height):
                    offset = start + y * 6
                    bits = int.from_bytes(previous[offset:offset + 6], 'little')
                    yield sum(((bits >> (2 * (x * 24 // width))) & 3) << (2 * x)
                              for x in range(width))
            rows = old_rows()
        for bits in rows:
            out += bits.to_bytes(stride, 'little')
    path.write_bytes(old + out)


if sys.argv[1] == '--add-4k':
    path = Path(sys.argv[-1])
    name, group, cell, baseline = faces[sha256(path.read_bytes()).hexdigest()]
    font = ImageFont.truetype(str(path), 120)
    advance = round(font.getlength('M'))
    add_4k(name, group)
    sys.exit(0)

banner = banner_font()
if sys.argv[1:] == ['--refresh-extended']:
    for name, group, _, _ in faces.values():
        build(name, group, True)
else:
    path = Path(sys.argv[-1])
    add_hd = sys.argv[1] == '--add-1080p'
    name, group, cell, baseline = faces[sha256(path.read_bytes()).hexdigest()]
    font = ImageFont.truetype(str(path), 120)
    advance = round(font.getlength('M'))
    build(name, group, add_hd=add_hd)
