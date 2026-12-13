"""Encode the shared WINMAN pointer and resize GP buffers."""
from pathlib import Path
import struct


def cursor_files():
    artwork = Path(__file__).resolve().parents[3]/'driver/video/winman/cursors'
    records = {}
    # Q9 two-bit cursor stream. No GCSet in the file.
    for name, slot, height in [('arrow', 1, 24), ('resize', 2, 16)]:
        art = (artwork/f'{name}.txt').read_text().splitlines()
        if len(art) > height or any(len(row)>16 for row in art):
            raise SystemExit('invalid cursor dimensions')
        pixels = ''.join(row.ljust(16,'.') for row in art).ljust(16*height,'.')
        image = bytes(sum('.#o+'.index(pixels[i+j]) << (2*j) for j in range(4))
                      for i in range(0,len(pixels),4))
        header = struct.pack('>5B3H',27,0x2b,0xcc,slot,0x86,16,height,len(image))
        records[name+'.cur'] = header+image
    # The horizontal and vertical arrows use the same two-bit GP format.
    def cursor(slot, art):
        pixels=''.join(art)
        image=bytes(sum('.#o+'.index(pixels[i+j]) << (2*j) for j in range(4))
                    for i in range(0,256,4))
        return struct.pack('>5B3H',27,0x2b,0xcc,slot,0x86,16,16,len(image))+image
    half=['................','................','....#......#....','...##......##...',
          '..#o#......#o#..','.#oo########oo#.','#oooooooooooooo#','oooooooooooooooo']
    horizontal=half+half[::-1]
    vertical=[''.join(col) for col in zip(*horizontal)]
    diagonal=[row.ljust(16,'.')[::-1] for row in
              (artwork/'resize.txt').read_text().splitlines()]
    records['edges.cur'] = cursor(3,horizontal)+cursor(4,vertical)+cursor(5,diagonal)
    return records


def install_cursors(system):
    dest = system/'CURSORS'
    dest.mkdir(exist_ok=True)
    for name, data in cursor_files().items():
        (dest/name).write_bytes(data)


def cursor_startup():
    return b''.join(f'merge /dd/SYS/CURSORS/{name} >/term\r'.encode('ascii')
                    for name in cursor_files())
