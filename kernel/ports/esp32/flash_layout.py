"""The ROM maps flash in 64 KiB pages. Keep the disk separate from boot aliases."""
import os
RADIO = os.environ.get("Q9E_RADIO") == "1"
PAGE = 65536
VOLUME_OFFSET = 0x110000 if RADIO else PAGE
BOOT_BASE = 0x3f410000
BANK_SIZE = 2 * PAGE
VOLUME_BASE = BOOT_BASE + BANK_SIZE
SECTORS = min(0x400000 - VOLUME_OFFSET, 0x3f800000 - VOLUME_BASE) // 512
FLAGS = [f'-DQ9E_VOLUME_OFFSET={VOLUME_OFFSET}U', f'-DQ9E_VOLUME_BASE={VOLUME_BASE}U',
         f'-DQ9E_BOOT_BASE={BOOT_BASE}U', f'-DQ9E_BANK_SIZE={BANK_SIZE}U',
         f'-DQ9E_SECTORS={SECTORS}U']


if RADIO:
    FLAGS.append("-DQ9E_RADIO=1")

def boot_volume(boot):
    """Reserve both boot banks before allocating any ordinary RBF files."""
    from rbf_image import RbfImage
    disk = RbfImage(SECTORS, 'Q9ESP32')
    if len(boot) > BANK_SIZE:
        raise ValueError('Q9Boot exceeds its reserved flash bank')
    # SS_Size changes logical length without freeing the reserved sectors.
    for name, offset, data in [('Q9Boot', PAGE, boot), ('Q9Boot.new', PAGE + BANK_SIZE, b'')]:
        disk.add_file(disk.root_fd, name, data, data_lsn=offset // 512, reserve_bytes=BANK_SIZE)
    return disk
