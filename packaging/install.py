#!/usr/bin/env python3
"""Offline Q9 media installer. Default operation only verifies a local artifact."""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import plistlib
import re
import stat
import subprocess
import sys
import tarfile


def digest(data):
    return hashlib.sha256(data).hexdigest()


def verified(folder, target):
    sums = {}
    for line in (folder/'SHA256SUMS').read_text().splitlines():
        sha, name = line.split('  ', 1)
        if name in sums or not re.fullmatch('[0-9a-f]{64}', sha):
            raise ValueError('Invalid SHA256SUMS')
        sums[name] = sha

    def read(name):
        if Path(name).name != name or name not in sums:
            raise ValueError('Unlisted file')
        data = (folder/name).read_bytes()
        if digest(data) != sums[name]:
            raise ValueError('Checksum failed for '+name)
        return data

    matches = [json.loads(read(n)) for n in sums if n.startswith('q9-') and n.endswith('.json')]
    matches = [r for r in matches if r['target'] == target]
    if len(matches) != 1:
        raise ValueError('Choose exactly one packaged target')
    report = matches[0]
    name = report['artifact']
    data = read(name)
    if digest(data) != report['sha256']:
        raise ValueError('Artifact differs from manifest')
    size = report['raw_bytes']
    if not 0 < size <= 512*1024*1024:
        raise ValueError('Unsupported image size')
    if name.endswith('.gz'):
        with gzip.GzipFile(fileobj=io.BytesIO(data)) as src:
            data = src.read(size+1)
    if len(data) != size:
        raise ValueError('Wrong uncompressed size')
    if name.endswith('.img.gz') and (size % 512 or data[510:512] != b'\x55\xaa'):
        raise ValueError('Invalid boot sector')
    return name, data


def write_checked(stream, image):
    view = memoryview(image)
    while view:
        n = stream.write(view[:1024*1024])
        if not n:
            raise OSError('Short write')
        view = view[n:]
    stream.flush()
    os.fsync(stream.fileno())
    stream.seek(0)
    for start in range(0,len(image),1024*1024):
        block = image[start:start+1024*1024]
        if stream.read(len(block)) != block:
            raise OSError('Readback failed at byte '+str(start))


def prepare(name, image, output):
    if name.endswith('.tar.gz'):
        with tarfile.open(fileobj=io.BytesIO(image),mode='r:') as archive:
            for m in archive:
                if not (m.isfile() or m.isdir()) or not m.name.startswith('Q9/') or '..' in Path(m.name).parts:
                    raise ValueError('Invalid archive member')
            output.mkdir()
            archive.extractall(output,filter='data')
        print('Run sh',output/'Q9/run.sh')
    else:
        with output.open('x+b') as stream:
            write_checked(stream,image)
        print('Verified',output)


def diskutil(*args):
    return subprocess.check_output(['/usr/sbin/diskutil',*args])


def identity(info, device, size):
    if (info.get('DeviceNode') != device or info.get('WholeDisk', info.get('Whole')) is not True or
            info.get('Internal') is not False or info.get('Removable') is not True or
            info.get('VirtualOrPhysical') != 'Physical' or info.get('Writable') is not True or
            info.get('TotalSize',0) < size or info.get('DeviceBlockSize') != 512 or
            not info.get('MediaName') or not info.get('DeviceTreePath')):
        raise ValueError('Requires a writable external removable physical disk with 512-byte sectors')
    return tuple(info.get(k) for k in ('DeviceNode','MediaName','TotalSize','DeviceTreePath','MediaUUID'))


def flash(device, image):
    if sys.platform != 'darwin' or not re.fullmatch(r'/dev/disk[1-9][0-9]*',device):
        raise ValueError('Use a whole external macOS disk such as /dev/diskN')
    if not sys.stdin.isatty():
        raise ValueError('Disk writes require local confirmation')
    def inspect():
        return identity(plistlib.loads(diskutil('info','-plist',device)),device,len(image))
    before = inspect()
    token = 'ERASE '+device
    print(f'{device}  {before[1]}  {before[2]:,} bytes')
    print('This replaces the partition table. All existing data on this disk may be lost.')
    if input('Type '+token+' to continue: ') != token:
        raise ValueError('Cancelled before writing')
    if inspect()!=before:
        raise ValueError('Disk changed')
    diskutil('unmountDisk', device)
    with open(device.replace('/dev/disk','/dev/rdisk'),'r+b',buffering=0) as stream:
        if not stat.S_ISCHR(os.fstat(stream.fileno()).st_mode) or inspect()!=before:
            raise ValueError('Disk changed before write')
        write_checked(stream,image)
    diskutil('eject',device)
    print('Verified and ejected',device)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target',nargs='?')
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument('--output',type=Path,help='create a new raw image, flash binary or emulator directory')
    actions.add_argument('--disk',help='erase and verify one removable macOS disk')
    args = parser.parse_args()
    folder = Path(__file__).resolve().parent
    if not args.target:
        parser.print_help()
        print('Targets:',', '.join(sorted(json.loads(p.read_text())['target'] for p in folder.glob('q9-*.json'))))
        return
    name, image = verified(folder,args.target)
    print(f'Verified {name} ({len(image):,} bytes unpacked)')
    if args.output:
        prepare(name,image,args.output)
    if args.disk:
        if args.target not in ('pi400','pizero','x86','x86-64') or not name.endswith('.img.gz'):
            raise ValueError('This target is not a disk image')
        flash(args.disk,image)


if __name__ == '__main__':
    try:
        main()
    except (ValueError,KeyError,OSError,EOFError,subprocess.CalledProcessError,tarfile.TarError) as error:
        sys.exit('Installation stopped. '+str(error))
