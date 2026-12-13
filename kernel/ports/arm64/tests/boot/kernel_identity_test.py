#!/usr/bin/env python3
"""Ensure the normal Pi and virt builds really contain the same kernel bytes."""
from pathlib import Path
import hashlib
import sys
here=Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[5] / 'tools'))
from q9build.module_format import crc24, CRC_RESIDUE
virt,pi=(Path(p).resolve() for p in sys.argv[1:3])
a=(virt/'kernel.mod').read_bytes();b=(pi/'kernel.mod').read_bytes()
assert a==b, 'Pi and QEMU kernel binaries differ'
assert crc24(a)==CRC_RESIDUE, 'kernel module CRC failed'
assert (virt/'modules/platform.mod').read_bytes()!=(pi/'modules/platform.mod').read_bytes(), 'platform module must select the hardware implementation'
print('Identical kernel.mod, distinct platform modules: '+hashlib.sha256(a).hexdigest())
