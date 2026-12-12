"""Regenerate a display stream with Pillow. Builds use the checked-in .fnt files.

Usage: python3 make_console_font.py path/to/font.ttf
Sources under https://raw.githubusercontent.com/
  adobe-fonts/source-code-pro/release/TTF/SourceCodePro-Medium.ttf
  google/fonts/main/ofl/ibmplexmono/IBMPlexMono-SemiBold.ttf
  google/fonts/main/ofl/jetbrainsmono/JetBrainsMono[wght].ttf
  google/fonts/main/ofl/vt323/VT323-Regular.ttf
"""
from hashlib import sha256
from pathlib import Path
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
path = Path(sys.argv[1])
name, group, cell, baseline = faces[sha256(path.read_bytes()).hexdigest()]
font = ImageFont.truetype(str(path), 120)
advance = round(font.getlength('M'))
with Path(__file__).with_name(name + '.fnt').open('wb') as out:
    for slot, (width, height) in enumerate(((8, 16), (12, 32), (24, 32)), 1):
        stride = width // 4
        out.write(struct.pack('>5B3H', 27, 0x2b, group, slot, 0x85, width, height, 95 * stride * height))
        for code in range(32, 127):
            image = Image.new('L', (advance, cell))
            ImageDraw.Draw(image).text((0, baseline), chr(code), font=font, fill=255, anchor='ls')
            ink = min(width, 20)
            sample = image.resize((ink, height), Image.Resampling.LANCZOS)
            image = Image.new('L', (width, height))
            image.paste(sample, ((width - ink) // 2, 0))
            for y in range(height):
                bits = sum(min(3, (image.getpixel((x, y)) + 42) // 80) << (2*x) for x in range(width))
                out.write(bits.to_bytes(stride, 'little'))
