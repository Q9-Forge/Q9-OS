"""Make Q9 BIOS files and a verified, disk-specific boot sector, without writing a disk."""
from pathlib import Path
import argparse
import hashlib
import struct
import tempfile
import uuid
import zlib

from pack_usb import bootstrap
from serial_install import validate

Q9 = uuid.UUID('a70b04be-9cb2-59ef-80f6-1b485bdc6163')
STAGE = 31 * 512
PREFIX = STAGE + 1024 + 65536


def build(image, *, native64=False):
    header, blocks = validate(image)
    if native64:
        from boot_check import local_modules
        from q9build.module_format import X86_64_MODULE_SYNC
        size = u32(header, 12) - 0x210000
        modules = local_modules(b''.join(blocks[132:])[:size], expected_sync=X86_64_MODULE_SYNC)
        require(modules[0][0].lower() == "kernel", "Expected a native kernel first")
    with tempfile.TemporaryDirectory() as work:
        code = bootstrap(Path(work), internal=True, high_ram=native64).ljust(16384, b'\0')
    # The two files fit the standard 2 MiB transfer limit. The run list
    # inserts the RAM disk between the protected mode loader and fallback.
    files = {'q9bios.sys': code[512:] + header + b''.join(blocks[:4]+blocks[132:]),
             'q9ram.sys': b''.join(blocks[4:132])}
    if native64:
        files = {name.replace("q9", "q964", 1): data for name, data in files.items()}
    return code[:440], files


def require(ok, message):
    if not ok:
        raise ValueError(message)


def u32(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def sectors(read, start, end, files, digest):
    """Read a FAT32 volume. Every entry must match the exact local build."""
    b = read(start, 1)
    spc, reserved, copies = b[13], int.from_bytes(b[14:16], 'little'), b[16]
    fat_size, root, total = u32(b,36), u32(b,44), u32(b,32)
    require(b[510:] == b'\x55\xaa' and b[11:13] == b'\0\2' and spc and not spc & (spc-1)
            and reserved and copies in (1,2) and fat_size and total <= end-start+1, 'Invalid FAT32 BPB')
    fat = start + reserved
    data = fat + copies * fat_size
    limit = min((start+total-data)//spc + 2, fat_size*128)
    cache, used = {}, set()

    def chain(c):
        while c < 0xffffff8:
            require(2 <= c < limit and c not in used, 'Bad or shared cluster')
            used.add(c)
            yield data + (c-2)*spc
            page = c//128
            if page not in cache:
                cache[page] = read(fat+page,1)
                if copies == 2:
                    require(cache[page] == read(fat+fat_size+page,1), 'FAT copies disagree')
            c = u32(cache[page], c%128*4) & 0xfffffff

    wanted = {name.encode() for name in files}
    index = {}
    for sector in chain(root):
        buf = read(sector, spc)
        for i in range(0,len(buf),32):
            entry = buf[i:i+32]
            if not entry[0]:
                break
            if entry[0] == 229 or entry[11] & 0x18:
                continue
            key = entry[:8].rstrip().lower()+b'.'+entry[8:11].rstrip().lower()
            if key in wanted:
                require(key not in index, 'Duplicate boot file')
                index[key] = entry
        else:
            continue
        break

    result = {}
    for name, content in files.items():
        entry = index.get(name.encode())
        require(entry and u32(entry,28)==len(content), 'Missing or wrong size '+name)
        cluster = int.from_bytes(entry[26:28]+entry[20:22], 'little')
        blocks = []
        for lba in chain(cluster):
            require(len(blocks)*512 < len(content), 'Unexpected extra cluster')
            blocks.extend(range(lba,lba+spc))
        require(len(blocks)*512 >= len(content), 'Truncated '+name)
        blocks = blocks[:len(content)//512]
        for i, (lba,n) in runs(blocks):
            require(digest(lba,n) == hashlib.sha256(content[i*512:(i+n)*512]).digest(),
                    'Disk bytes differ for '+name)
        result[name] = blocks
    prefix = 'q964' if 'q964bios.sys' in result else 'q9'
    bios = result[prefix+'bios.sys']
    return bios[:PREFIX//512]+result[prefix+'ram.sys']+bios[PREFIX//512:]


def runs(blocks):
    i = 0
    while i < len(blocks):
        j = i+1
        while j<len(blocks) and blocks[j]==blocks[j-1]+1:
            j += 1
        yield i, (blocks[i], j-i)
        i = j


def plan(read, size, guid, code, files, digest=None):
    """Return the before/after MBR. Refuse foreign boot code and hybrid layouts."""
    old = read(0,1)
    require(old[510:]==b'\x55\xaa' and old[450]==0xee and u32(old,454)==1 and
            not any(old[462:510]) and not any(old[:440]), 'Expected blank protective MBR')
    require(len(code)==440 and code[436:]==b'Q9HD', 'Unknown bootstrap')
    tables = []
    for lba, other in ((1,size-1),(size-1,1)):
        h = bytearray(read(lba,1))
        crc = u32(h,16)
        h[16:20] = bytes(4)
        require(h[:8]==b'EFI PART' and u32(h,12)==92 and zlib.crc32(h[:92])==crc
                and struct.unpack_from('<QQ',h,24)==(lba,other)
                and struct.unpack_from('<II',h,80)==(128,128), 'Invalid GPT header')
        where = struct.unpack_from('<Q',h,72)[0]
        require(where == (2 if lba==1 else size-33), 'Unexpected partition array location')
        entries = read(where,32)
        require(zlib.crc32(entries)==u32(h,88), 'Invalid GPT table')
        tables.append((h[40:72],entries))
    require(tables[0]==tables[1], 'GPT copies disagree')
    first,last = struct.unpack_from('<QQ',h,40)
    require(first>=34 and last<size-33 and last<2**32, 'Unsupported disk bounds')
    spans, selected = [], []
    for i in range(0,len(entries),128):
        e = entries[i:i+128]
        if not any(e[:16]):
            continue
        a,b = struct.unpack_from('<QQ',e,32)
        require(first<=a<=b<=last and all(b<x or a>y for x,y in spans),'Invalid partition bounds')
        spans.append((a,b))
        if e[:16] == Q9.bytes_le:
            require(e[16:32]==guid.bytes_le, 'Q9 partition ID mismatch')
            selected.append((a,b))
    require(len(selected)==1,'Expected one Q9 partition')
    if digest is None:
        digest = lambda lba,n: hashlib.sha256(read(lba,n)).digest()
    blocks = sectors(read,*selected[0],files,digest)

    new = bytearray(code+old[440:])
    bios = files.get('q964bios.sys') or files['q9bios.sys']
    struct.pack_into('<I',new,252,zlib.crc32(bios[:STAGE]))
    for i, (_,run) in enumerate(runs(blocks)):
        require(i<30,'Boot files too fragmented')
        struct.pack_into('<IH',new,256+i*6,*run)
    return old, bytes(new)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--disk',type=Path,help='offline raw image for planning only')
    parser.add_argument('--guid',type=uuid.UUID)
    parser.add_argument("--native64", action="store_true")
    args = parser.parse_args()
    code, files = build(args.image.read_bytes(), native64=args.native64)
    args.output.mkdir(parents=True,exist_ok=False)
    if args.disk:
        if not args.guid:
            parser.error('--disk requires --guid')
        with args.disk.open('rb') as disk:
            def read(start,count):
                disk.seek(start*512)
                return disk.read(count*512)
            old, new = plan(read,args.disk.stat().st_size//512,args.guid,code,files)
        (args.output/'original.mbr').write_bytes(old)
        (args.output/'internal.mbr').write_bytes(new)
    else:
        for name, content in files.items():
            (args.output/name).write_bytes(content)
