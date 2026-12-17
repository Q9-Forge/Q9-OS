#!/usr/bin/env python3
"""Build q9boot: kernel first, followed by the selected startup modules."""
from pathlib import Path
import json
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.module_format import crc24, CRC_RESIDUE, seal


def boot_bytes(out, names):
    images=[(out/'kernel.mod').read_bytes()]
    images.extend((out/'modules'/(name+'.mod')).read_bytes() for name in names)
    for image in images:
        if crc24(image)!=CRC_RESIDUE:
            raise ValueError('invalid module CRC')
    # Kernel places modules on pages in 1..2 MiB, reserving its first page
    # for the handoff and directory. The SD loader checks these limits before handoff.
    if len(images)>128 or sum((len(m)+4095)&~4095 for m in images)>0xff000:
        raise ValueError('boot modules exceed kernel bootstrap placement area')
    # Seal the raw stream length into the reserved relocation profile word.
    # Keep the standalone kernel.mod identical across boards.
    kernel = bytearray(images[0])
    kernel[0x64:0x68] = sum(map(len, images)).to_bytes(4, 'little')
    images[0] = seal(kernel)
    return b''.join(images)


def build(out):
    names=json.loads((out/'bootmodules.json').read_text())
    data=boot_bytes(out, names)
    (out/'q9boot').write_bytes(data)
    (out/'rootfs/DD/q9boot').write_bytes(data)
    print(f'Built q9boot: {len(data)} bytes, kernel + {len(names)} startup modules')

if __name__=='__main__':
    build(Path(sys.argv[1]).resolve())
