"""Portable OS-9 common header and CRC-24 encoding (byte-oriented)."""
import struct

MODULE_SYNC = 0xff79
ARM32_MODULE_SYNC = 0x4132  # Provisional ARMv6 port identifier
RISCV_MODULE_SYNC = 0x5652
X86_64_MODULE_SYNC = 0x3658  # Experimental x86-64 ABI
HEADER_SIZE = 88
FORMAT_REVISION = 2
CRC_RESIDUE = 0x800fe3


def crc24(data, accumulator=0xffffff):
    for byte in data:
        accumulator ^= byte << 16
        for _ in range(8):
            accumulator = ((accumulator << 1) ^ (0x800063 if accumulator & 0x800000 else 0)) & 0xffffff
    return accumulator


def seal_header(header, size):
    """Set the declared length and parity in a little-endian Q9 header."""
    struct.pack_into('<I', header, 4, size)
    struct.pack_into('<H', header, HEADER_SIZE - 2, 0)
    parity = 0xffff
    for value, in struct.iter_unpack('<H', header[:HEADER_SIZE]):
        parity ^= value
    struct.pack_into('<H', header, HEADER_SIZE - 2, parity)


def trailer(data):
    """Encode the three complemented CRC bytes after the reserved zero."""
    return (crc24(data) ^ 0xffffff).to_bytes(3, 'big')


def seal(image):
    """Image includes a reserved zero+CRC24 trailer; seal parity before CRC."""
    image = bytearray(image)
    if len(image) < HEADER_SIZE + 4 or len(image) % 4:
        raise ValueError('module must include an aligned four-byte CRC field')
    seal_header(image, len(image))
    image[-4] = 0
    image[-3:] = trailer(image[:-3])
    assert crc24(image) == CRC_RESIDUE
    return image


def check_command(target, name, data, expected_sync):
    if len(data) < HEADER_SIZE+4:
        raise ValueError(f'{target} truncated CMDS/{name}')
    sync, rev, size, offset, kind = struct.unpack_from('<HHI4xI2xH', data)
    if (sync!=expected_sync or rev!=FORMAT_REVISION or size!=len(data) or kind!=0x101
            or not HEADER_SIZE<=offset<size-4
            or not data.startswith(name.encode('ascii')+b'\0', offset)
            or crc24(data)!=CRC_RESIDUE):
        raise ValueError(f'{target} invalid module header, name or CRC in CMDS/{name}')


def fixed_kernel(image, symbols, sync, *, state_base=None, stack_base=None):
    """Seal a fixed-address kernel with separate mutable state and stack."""
    base = symbols["q9a_kernel_module"]
    if state_base is None:
        state_base = symbols["__bss_start"]
    if stack_base is None:
        stack_base = symbols["__data_end"]
    image[:HEADER_SIZE] = bytes(HEADER_SIZE)
    struct.pack_into("<HHI", image, 0, sync, FORMAT_REVISION, len(image))
    struct.pack_into("<I", image, 0x0c, symbols["q9a_kernel_name"] - base)
    struct.pack_into("<HHHH", image, 0x10, 0x555, 0x0c01, 0xa000, 1)
    struct.pack_into("<I", image, 0x24, symbols["q9a_kernel_entry"] - base)
    struct.pack_into("<I", image, 0x2c, symbols["__bss_end"] - state_base)
    struct.pack_into("<I", image, 0x30, symbols["__stack_top"] - stack_base)
    return seal(image)

def native_system_module(payload, symbols, sync, kind):
    """Pack a position-independent system module without private data."""
    if symbols["__bss_end"] != symbols["__bss_start"]:
        raise ValueError("system module cannot have private BSS")
    if symbols["q9a_program_entry"] != HEADER_SIZE:
        raise ValueError("unexpected system module entry")
    image = bytearray(HEADER_SIZE) + payload
    struct.pack_into("<HHI", image, 0, sync, FORMAT_REVISION, len(image))
    struct.pack_into("<I", image, 0x0c, symbols["q9a_module_name"])
    struct.pack_into("<HHHH", image, 0x10, 0x555, kind, 0xa000, 1)
    struct.pack_into("<I", image, 0x24, HEADER_SIZE)
    return seal(image)
