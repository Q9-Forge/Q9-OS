"""Portable OS-9 common header and CRC-24 encoding (byte-oriented)."""
import struct

MODULE_SYNC = 0xff79
RISCV_MODULE_SYNC = 0x5652
HEADER_SIZE = 88
FORMAT_REVISION = 2
CRC_RESIDUE = 0x800fe3


def crc24(data, accumulator=0xffffff):
    for byte in data:
        accumulator ^= byte << 16
        for _ in range(8):
            accumulator = ((accumulator << 1) ^ (0x800063 if accumulator & 0x800000 else 0)) & 0xffffff
    return accumulator


def seal(image):
    """Image includes a reserved zero+CRC24 trailer; seal parity before CRC."""
    image = bytearray(image)
    if len(image) < HEADER_SIZE + 4 or len(image) % 4:
        raise ValueError('module must include an aligned four-byte CRC field')
    struct.pack_into('<I', image, 4, len(image))
    struct.pack_into('<H', image, 86, 0)
    parity = 0xffff
    for value, in struct.iter_unpack('<H', image[:88]):
        parity ^= value
    struct.pack_into('<H', image, 86, parity)
    image[-4:] = bytes(4)
    checksum = crc24(image[:-3]) ^ 0xffffff
    image[-3:] = checksum.to_bytes(3, 'big')
    assert crc24(image) == CRC_RESIDUE
    return image
