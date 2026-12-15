"""Q9SYNC1 file protocol shared by raw serial and printable SCF links."""
import ctypes
import ctypes.util
from functools import lru_cache
import re
import struct
import zlib


@lru_cache(maxsize=1)
def compressor():
    lib = ctypes.util.find_library('lz4')
    if lib:
        return getattr(ctypes.CDLL(lib), 'LZ4_compress_HC', None)


def compress(data):
    fn = compressor()
    if not fn:
        return data
    buf = ctypes.create_string_buffer(len(data))
    n = fn(data, buf, len(data), len(data), 10)
    return buf.raw[:n] if 0 < n < len(data) else data

def frame(data):
    return data + struct.pack('<I', zlib.crc32(data))

def check_path(name):
    if not isinstance(name, str) or not 0 < len(name) <= 95:
        raise ValueError(f'Invalid distribution path {name!r}')
    parts = name.split('/')
    if any(not re.fullmatch(r'[a-zA-Z0-9_-][a-zA-Z0-9_.-]*', part)
           or part.endswith('.') for part in parts):
        raise ValueError(f'Invalid distribution path {name!r}')
    root = parts[0].lower()
    if root in ('q9boot.old', 'q9boot.new') or (root=='q9boot' and len(parts)>1):
        raise ValueError('The boot receiver owns q9boot.old and q9boot.new')


def checked_files(files):
    """Reject unsupported paths and sizes before starting a serial session."""
    files = list(files)
    for name, data in files:
        check_path(name)
        if not 0 < len(data) <= 2**21:
            raise ValueError(f'Invalid file size for {name!r}')
    return files


def send_files(link, files, report, progress=None, *, block_size=4096, uncompressed=()):
    """Start at the first header request. Return payload bytes and writes."""
    total = changed = 0
    for name, data in files:
        path = name.encode('ascii')
        raw = data if name in uncompressed else compress(data)
        last = frame(struct.pack('<III96s', len(data), zlib.crc32(data), len(raw), path))
        link.send(last)
        pos = 0
        while True:
            state = chr(link.byte(120))
            if state in 'WS':
                if link.byte() != ord('H'):
                    raise ValueError('Missing header request')
                changed += state == 'W'
                report(state, name, pos)
                break
            if state == 'R':
                link.send(last)
                continue
            if state == 'V' and pos == len(raw) and hasattr(link, 'commit'):
                link.commit()
                continue
            if state != 'B' or pos >= len(raw):
                raise ValueError(f'{name}: receiver replied {state!r} at {pos}')
            if progress and not pos:
                progress(f'Uploading {name}: 0%')
            block = raw[pos:pos+block_size]
            last = frame(block)
            link.send(last)
            pos += len(block)
            total += len(block)
            if progress:
                progress(f'Uploading {name}: {pos*100//len(raw)}%')
    link.send(frame(bytes(108)))
    if link.byte() != ord('K'):
        raise ValueError('Missing completion')
    return total, changed
