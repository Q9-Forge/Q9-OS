"""Add the Q9 CRC trailer to a parity/size-finalized module image."""
def crc24(data):
    crc=0xffffff
    for value in data:
        crc ^= value << 16
        for _ in range(8):
            crc=((crc << 1) ^ (0x800063 if crc & 0x800000 else 0)) & 0xffffff
    return (~crc)&0xffffff

def seal_crc(path):
    content=bytearray(path.read_bytes())
    content[-3:]=crc24(content[:-3]).to_bytes(3,'big')
    path.write_bytes(content)
