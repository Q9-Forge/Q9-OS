"""Compare the PC loader's ordered (name, type/language) boot contract."""
from functools import reduce
from itertools import zip_longest
from operator import xor
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from q9build.module_format import HEADER_SIZE, FORMAT_REVISION, CRC_RESIDUE, crc24


def local_modules(data, *, expected_sync=0x4afc):
    if not 0 < len(data) <= 1024 * 1024:
        raise ValueError('SATA q9boot must be nonempty and at most 1 MiB')
    offset = 0
    modules = []
    while offset < len(data):
        header = data[offset:offset + HEADER_SIZE]
        if len(header) != HEADER_SIZE:
            raise ValueError(f'Truncated module header at byte {offset}')
        sync, revision, size, name, kind, entry = struct.unpack_from('<HHI4xI2xH16xI', header)
        image = data[offset:offset + size]
        end = image.find(b'\0', name, size - 4)
        if (sync != expected_sync or revision != FORMAT_REVISION or len(image) != size
                or name < HEADER_SIZE or end <= name or not kind
                or (entry and not HEADER_SIZE <= entry < size - 4)
                or reduce(xor, struct.unpack(f'<{HEADER_SIZE // 2}H', header)) != 0xffff
                or image[-4] or crc24(image) != CRC_RESIDUE):
            raise ValueError(f'Invalid q9boot module at byte {offset}')
        modules.append((image[name:end].decode('ascii'), kind))
        offset += size
    return modules


def target_modules(link, device):
    command = f'ident -q /{device}/q9boot'.encode()
    link.send(command + b'\r')
    prompt = b'q9$ '
    output = link.wait(prompt, 30)
    modules = []
    for line in output[:-len(prompt)].splitlines():
        line = line.strip()
        if not line or line == command:
            continue
        row = re.fullmatch(rb'\d+\s+\$([\da-fA-F]{4})\s+\$\w+\s+\$\w+\s+\.\s+(\S+)', line)
        if not row:
            raise ValueError(f'Cannot verify /{device}/q9boot: {line!r}')
        modules.append((row[2].decode('ascii'), int(row[1], 16)))
    if not modules or modules[0] != ('kernel', 0x0c01):
        raise ValueError(f'Incomplete module listing for /{device}/q9boot')
    return modules


def check_boot(link, candidate=None):
    """Use the recovery disk bundled with the running USB bank, even on SATA."""
    sata = local_modules(candidate) if candidate is not None else target_modules(link, 'h0')
    usb = target_modules(link, 'r0')
    for i, (expected, actual) in enumerate(zip_longest(usb, sata), 1):
        if expected != actual:
            def label(module):
                return f'{module[0]} ({module[1]:04X})' if module else 'end of stream'
            raise ValueError(f'Boot module {i} differs. USB has {label(expected)}, '
                             f'SATA has {label(actual)}. Install the matching USB '
                             'image with serial_install.py --reboot, then retry.')
    return len(usb)
