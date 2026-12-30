"""Regenerate a display stream with Pillow. Builds use the checked-in .fnt files.

Usage: python3 make_console_font.py path/to/font.ttf
       python3 make_console_font.py --unicode path/to/font.ttf
       python3 make_console_font.py --refresh-extended
--unicode keeps the 256 slots of the checked-in file and renders the
characters of unicode.h after them. --refresh-extended renews the WildBits slots.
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


def extended():
    """Return the characters after the 256 slots, in the order of unicode.h."""
    text = (Path(__file__).parents[1]/'unicode.h').read_text()
    table = re.search(r'wm_extra\[\] = \{(.*?)\}', text, re.S)[1]
    return [*range(0xa0, 0x100), *(int(c, 16) for c in re.findall(r'0x[0-9a-f]+', table))]


# Cell sizes of GP buffers 1 to 6. The last one serves the default family at 4K.
sizes = ((8, 16), (12, 32), (24, 32), (15, 22), (24, 45), (30, 45))
UHD_FAMILY = 'console'


def ink_width(width):
    """Keep the letters of wide cells slimmer than the cell."""
    return 25 if width == 30 else min(width, 20)


def block_glyph(code, width, height):
    """Draw half blocks, shades and marks that a typeface may lack or misalign."""
    ink = ink_width(width)
    left, middle = (width - ink) // 2, height // 2
    for y in range(height):
        row = 0
        for x in range(width):
            u, v = x - left, (y - height // 4) * 2
            on = {0x2580: y < middle, 0x2584: y >= middle, 0x2588: True,
                  0x2591: not (x + 2*y) % 4, 0x2592: not (x + y) % 2, 0x2593: bool((x + 2*y) % 4),
                  0x25a0: 0 < u < ink - 1 and 0 <= v < height,
                  0x25b2: 0 <= v < height and abs(2*u - ink + 1) * height <= ink * v,
                  0x25bc: 0 <= v < height and abs(2*u - ink + 1) * height <= ink * (height - v),
                  0x25cf: (2*u - ink + 1)**2 * height**2 + (2*v - height)**2 * ink**2 <= (ink * height)**2 * 3 // 4,
                  }[code]
            row |= 3*on << (2*x)
        yield row


arrows = range(0x2190, 0x2195)
blocks = {0x2580, 0x2584, 0x2588, 0x2591, 0x2592, 0x2593, 0x25a0, 0x25b2, 0x25bc, 0x25cf}


def arrow_glyph(code, width, height):
    """Draw a one-cell arrow for a typeface without one."""
    ink = ink_width(width)
    left, reach = (width - ink) // 2, ink / 2
    for y in range(height):
        row = 0
        for x in range(width):
            u, v = x - left - (ink - 1) / 2, y - (height - 1) / 2
            if code in (0x2191, 0x2193):
                u, v = v, u
            heads = {0x2190: (-1,), 0x2191: (-1,), 0x2192: (1,), 0x2193: (1,), 0x2194: (-1, 1)}[code]
            on = abs(v) <= reach / 6 and abs(u) < reach - 1
            for side in heads:
                tip = reach - side * u
                on = on or (0 <= tip <= reach / 1.5 and abs(v) <= tip)
            row |= 3*on << (2*x)
        yield row


def extended_glyph(code, width, height):
    if code in blocks:
        return block_glyph(code, width, height)
    if code in arrows and bytes(font.getmask(chr(code))) == bytes(font.getmask('\U000f1234')):
        return arrow_glyph(code, width, height)
    return ascii_glyph(code, width, height)


def ascii_glyph(code, width, height):
    image = Image.new('L', (advance, cell))
    ImageDraw.Draw(image).text((0, baseline), chr(code), font=font, fill=255, anchor='ls')
    ink = ink_width(width)
    sample = image.resize((ink, height), Image.Resampling.LANCZOS)
    image = Image.new('L', (width, height))
    image.paste(sample, ((width - ink) // 2, 0))
    for y in range(height):
        yield sum(min(3, (image.getpixel((x, y)) + 42) // 80) << (2*x) for x in range(width))


def load_header(group, slot, width, height, length):
    if length > 65535:
        return struct.pack('>5B2HI', 27, 0x6e, group, slot, 0x85, width, height, length)
    return struct.pack('>5B3H', 27, 0x2b, group, slot, 0x85, width, height, length)


def read_slots(path, group):
    """Return the glyph bytes of each buffer in a checked-in file."""
    data, pos, slots = path.read_bytes(), 0, []
    while pos < len(data):
        width, height = sizes[len(slots)]
        end = pos + (13 if data[pos+1] == 0x6e else 11)
        length = int.from_bytes(data[pos+9:end], 'big')
        header = load_header(group, len(slots) + 1, width, height, length)
        if data[pos:end] != header or end + length > len(data):
            raise ValueError(path)
        slots.append(data[end:end+length])
        pos = end + length
    return slots


def banner_glyph(glyph, width, height):
    for y in range(height):
        yield sum(3 << (2*x) for x in range(width) if glyph[y*8//height] & (128 >> (x*8//width)))


def build(name, group, mode):
    path = Path(__file__).with_name(name + '.fnt')
    old = read_slots(path, group) if mode else None
    out = bytearray()
    for slot, (width, height) in enumerate(sizes if name == UHD_FAMILY else sizes[:-1]):
        stride = (width + 3) // 4
        size = stride * height

        def pack(rows):
            return b''.join(bits.to_bytes(stride, 'little') for bits in rows)

        def keep(code):
            glyph = old[slot][code*size:(code+1)*size]
            if len(glyph) != size:
                raise ValueError(f'Missing glyph {code} in slot {slot+1} of {path}')
            return glyph

        body = bytearray()
        for code, glyph in enumerate(banner):
            letter = 32 <= code <= 126
            if mode == '--unicode' or (mode and letter):
                body += keep(code)
            else:
                body += pack(ascii_glyph(code, width, height) if letter else banner_glyph(glyph, width, height))
        for index, code in enumerate(extra, 256):
            body += keep(index) if mode == '--refresh-extended' else pack(extended_glyph(code, width, height))
        out += load_header(group, slot + 1, width, height, len(body)) + body
    path.write_bytes(out)


banner = banner_font()
extra = extended()
if sys.argv[1:] == ['--refresh-extended']:
    for name, group, _, _ in faces.values():
        build(name, group, sys.argv[1])
else:
    path = Path(sys.argv[-1])
    name, group, cell, baseline = faces[sha256(path.read_bytes()).hexdigest()]
    font = ImageFont.truetype(str(path), 120)
    advance = round(font.getlength('M'))
    build(name, group, '--unicode' if sys.argv[1] == '--unicode' else None)
