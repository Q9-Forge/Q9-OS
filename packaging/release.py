"""Assemble local trial media from staged Q9 builds. Never writes devices."""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import struct
import sys
import tarfile
import tempfile

from quickstart import generate
from inventory import root, tools, resolve, package_pi400, boot_names
from distribution import desktop, PC_STARTUP, manifest
from inventory import startup_loads
from q9build.bom import TARGETS, expand

here = Path(__file__).resolve().parent
image = root/'tools/image'
ports = root/'kernel/ports'
spec = json.loads((here/'release.json').read_text())
sys.path.extend(map(str, [image, image/'x86', ports/'esp32']))
from common.extract_rbf_file import Rbf
from common.sync_protocol import check_path


def sha(data):
    return hashlib.sha256(data).hexdigest()


def checked(path, digest):
    data = path.read_bytes()
    if sha(data) != digest:
        raise ValueError('checksum mismatch for '+path.name)
    return data


def add_games(files, folder, target):
    # A reviewed selection is explicit. Never enumerate someone's game tree.
    policy = json.loads((folder/'approved.json').read_text())[target]
    if not policy.get('notice') or not policy.get('files'):
        raise ValueError('missing game selection or notice')
    for name, digest in policy['files'].items():
        check_path(name)
        if name != 'SYS/walk.ike' and not name.startswith(('CMDS/', 'GAMES/', 'SCRIPTS/')):
            raise ValueError('unexpected add-on destination '+name)
        if name in files:
            raise ValueError('add-on would replace '+name)
        files[name] = checked(folder/target/name, digest)
    files['SYS/games.txt'] = checked(folder/target/'NOTICE.txt', policy['notice'])


def sd(target, build, firmware, work, minimal):
    if target == 'pi400':
        bom = resolve(target, wifi=not minimal, full=not minimal)
        dd = work/'DD'
        package_pi400(build, dd, bom)
    else:
        bom = resolve(target)
        dd = build/'rootfs/DD'
    files = {f:(dd/f).read_bytes() for f in bom['files'] if f!='startup'}
    if boot_names(files['q9boot']) != bom['resident']:
        raise ValueError('SD boot order differs from BOM')
    for f,data in files.items():
        if f.startswith('MODULES/') and boot_names(data)!=[Path(f).name]:
            raise ValueError('bad module '+f)
    files['startup']=(dd/'startup').read_bytes()
    for name,digest in spec['targets'][target]['firmware'].items():
        files[name]=checked(firmware/name,digest)
    files['config.txt']=(here/(target+'.txt')).read_bytes()
    return files


FAT_MIB=128
RBF_MIB=0
DATA_MIB=0


def add_partition(path, number, kind, mib, volume=None):
    """Append an MBR partition behind the previous one, 1 MiB aligned.

    volume is an image made by fat_volume(); its first partition becomes the contents."""
    with path.open('r+b') as image:
        mbr=bytearray(image.read(512))
        entries=[struct.unpack_from('<B3xII',mbr,446+16*i+4) for i in range(4)]
        if entries[number-1][0] or not entries[0][2]:
            raise ValueError(f'partition {number} is already in use')
        end=max(start+count for _,start,count in entries)
        start=(end+2047)//2048*2048
        count=mib*2048
        if volume:
            with volume.open('rb') as src:
                first,count=struct.unpack_from('<II',src.read(512),446+8)
                image.truncate((start+count)*512)
                src.seek(first*512)
                image.seek(start*512)
                while block:=src.read(1<<20):
                    if block.strip(b'\0'): image.write(block)
                    else: image.seek(len(block),1)
            # The boot sector and its copy name the start of the partition.
            image.seek(start*512)
            backup=struct.unpack_from('<H',image.read(512),50)[0]
            for sector in (0,backup):
                image.seek((start+sector)*512+28)
                image.write(struct.pack('<I',start))
        struct.pack_into('<B3sB3sII',mbr,446+16*(number-1),0,b'\xfe\xff\xff',kind,b'\xfe\xff\xff',start,count)
        image.seek(0);image.write(mbr)
        image.truncate((start+count)*512)


def fat_volume(path, mib, label, work, names=()):
    """Create a disk image with one FAT32 partition. names are files below work/card."""
    vendor=root/'manager/fatfm/vendor'
    tool=work/('fat-'+path.stem)
    subprocess.run([os.getenv('HOSTCC','cc'),'-O2','-DFF_USE_MKFS=1','-DFF_USE_LABEL=1',f'-DQ9_FAT_MIB={mib}u','-I',vendor,
                    here/'fat_image.c',vendor/'ff.c',vendor/'ffunicode.c','-o',tool],check=True)
    subprocess.run([tool,path,label,*names],cwd=work/'card',check=True)
    with path.open('rb') as src:
        mbr=src.read(512)
    if mbr[510:]!=b'\x55\xaa' or mbr[450] not in (11,12):
        raise ValueError('expected FAT32 first partition')
    return path


def fat(files, work):
    """SD image: FAT32 boot volume, then optionally the RBF volume /c0 and the FAT32 volume /data."""
    write_files(work/'card',files)
    path=fat_volume(work/'card.img',FAT_MIB,'Q9BOOT',work,sorted(files))
    if RBF_MIB:
        # Unformatted. format /c0 creates the file system on the target.
        add_partition(path,2,0xda,RBF_MIB)
    if DATA_MIB:
        volume=fat_volume(work/'data.img',DATA_MIB,'Q9DATA',work)
        add_partition(path,3,0x0c,DATA_MIB,volume)
        volume.unlink()
    return path


def pc(build, work, minimal):
    from build_dist import graphics
    from distribution import APPLICATIONS
    pins=json.loads((build/'recovery-only.json').read_text())
    files={}
    for name in ('q9boot','q9boot.elf'):
        (work/name).write_bytes(checked(build/name,pins[name]))
    boot = (work/'q9boot').read_bytes()
    names = boot_names(boot)
    if names != ['kernel', *expand('x86','boot')]:
        raise ValueError('x86 boot modules differ from the release BOM')
    bom = resolve('x86')
    offset = 0
    resident = bytearray()
    for name in names:
        end = offset + int.from_bytes(boot[offset+4:offset+8], 'little')
        if 'MODULES/'+name in bom['files']:
            files['MODULES/'+name] = boot[offset:end]
        else:
            resident.extend(boot[offset:end])
        offset = end
    if boot_names(resident) != bom['resident']:
        raise ValueError('incorrect live boot order')
    (work/'q9boot').write_bytes(resident)
    for name in ('cfg/rbram','rbata/rbata'):
        (work/name).parent.mkdir()
        shutil.copyfile(build/name,work/name)
    if not minimal:
        graphics(build,work/'graphics')
    for path in bom['files']:
        if path.startswith('CMDS/'):
            name=Path(path).name
            if minimal and name not in spec['minimal']:
                continue
            src=work/'graphics' if name in APPLICATIONS else build/'cmds'
            files[path]=(src/name).read_bytes()
    files.update({k:v.read_bytes() if isinstance(v,Path) else v
                  for k,v in desktop([Path(n).name for n in files],after=PC_STARTUP).items()})
    files['startup'] = startup_loads(bom) + files['startup']
    files['SYS/motd']=b'Q9 live RAM disk. Changes disappear on reboot.\r'
    return files


def usb(files,work):
    from live_disk import live_disk
    from serial_install import validate
    live_disk(work,files)
    path=work/'q9-usb.img'
    validate(path.read_bytes())
    return path


def live64(build):
    """Accept only a clean standalone build with two matching boot banks."""
    from serial_install import validate
    boot = (build/'q9boot').read_bytes()
    if boot_names(boot) != resolve('x86-64')['resident']:
        raise ValueError('expected standalone x86-64 boot inventory')
    # This profile has no CMDS directory. Check each resident program separately.
    pos = 0
    for name in resolve('x86-64')['resident']:
        size = int.from_bytes(boot[pos+4:pos+8], 'little')
        if boot[pos+18:pos+20] == b'\x01\x01' and name != 'sysgo':
            validate_commands({'CMDS/'+name: boot[pos:pos+size]})
        pos += size
    path = build/'q9-usb.img'
    data = path.read_bytes()
    header, blocks = validate(data)
    size = int.from_bytes(header[12:16], 'little')
    payload = b''.join(blocks)
    offset = 0x210000
    if (size != offset+len(boot) or payload[offset:size] != boot or
            header != data[20480:21504] or payload != data[4194304:4194304+len(payload)] or
            any(data[4194304+len(payload):]) or any(data[32768+len(payload):4194304])):
        raise ValueError('standalone USB image differs from build')
    return {'q9boot':boot}, path


def flash(build, work, minimal):
    from flash_image import assemble, disk_commands
    from flash_layout import VOLUME_OFFSET
    catalog=dict(disk_commands(build/'modules'))
    names=[f[5:] for f in resolve('esp32')['files'] if f.startswith('CMDS/')]
    boot=(build/'Q9Boot').read_bytes()
    programs={n:catalog[n] for n in names if not minimal or n in spec['minimal']}
    data,disk=assemble((build/'loader.bin').read_bytes(),boot,programs.items())
    dest=work/'flash.bin'
    dest.write_bytes(data)
    (work/'check.img').write_bytes(dest.read_bytes()[VOLUME_OFFSET:VOLUME_OFFSET+len(disk)])
    check=Rbf(work/'check.img')
    files={'Q9Boot':boot, **{'CMDS/'+n:d for n,d in programs.items()}}
    for name in ('startup','SYS/motd'):
        files[name]=check.read_path('/dd/'+name)
    for name,b in files.items():
        if check.read_path('/dd/'+name)!=b:
            raise ValueError('flash readback failed: '+name)
    return files,dest


def write_files(folder, files):
    for name,data in files.items():
        dest=folder/name
        dest.parent.mkdir(parents=True,exist_ok=True)
        dest.write_bytes(data)
        if name.startswith('CMDS/'):
            dest.chmod(0o755)


def virtual(target, build, work, minimal):
    cfg=spec['targets'][target]
    bom=resolve(target)
    if json.loads((build/'bootmodules.json').read_text())!=bom['resident'][1:]:
        raise ValueError('virtual boot modules differ from BOM')
    paths=list(bom['files'])
    files={n:(build/'rootfs/DD'/n).read_bytes() for n in paths
           if not minimal or not n.startswith('CMDS/') or n[5:] in spec['minimal']}
    folder=work/'Q9'
    write_files(folder/'share/DD', files)
    (folder/'share/DD/SYS').mkdir(exist_ok=True)
    shutil.copyfile(build/cfg['elf'],folder/cfg['elf'])
    shutil.copyfile(image/'common/drivewire.sh',folder/'drivewire.sh')
    launcher=folder/'run.sh'
    launcher.write_text("""#!/bin/sh
set -eu
out=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
share="$out/share"
server=${Q9_SERVER:-drivewire-server}
command -v "$server" >/dev/null 2>&1 || {
    echo "DriveWire server missing. Set Q9_SERVER to its executable path." >&2
    exit 1
}
export Q9_DRIVEWIRE_LOOPBACK=1
port=${Q9_PORT:-65504}
. "$out/drivewire.sh"
start_drivewire
"""+(ports/cfg['port']/'qemu.sh').read_text())
    launcher.chmod(0o755)
    archive=work/'qemu.tar'
    with tarfile.open(archive,'w') as tar:
        for f in sorted(folder.rglob('*')):
            if not (f.is_file() or f.is_dir()):
                continue
            info=tar.gettarinfo(str(f),str(f.relative_to(work)))
            info.uid=info.gid=info.mtime=0
            info.uname=info.gname=''
            if f.is_dir():
                tar.addfile(info)
                continue
            with f.open('rb') as src:
                tar.addfile(info,src)
    return files,archive


def validate_commands(files):
    """Catch stale update files and missing help strings before distribution."""
    for path, data in files.items():
        if not path.upper().startswith('CMDS/'):
            continue
        if path.lower().endswith(('.old', '.new')):
            raise ValueError(f'stale update file: {path}')
        text = data.lower()
        if b'usage:' not in text and b'syntax:' not in text:
            raise ValueError(f'missing command help: {path}')


def validate_layout(bom, files, profile):
    validate_commands(files)
    target = bom['target']
    layout = TARGETS[target]
    expected = set(bom['files']).difference(layout.get('live_exclude', []))
    expected.update(layout.get('live_include', []))
    cfg = spec['targets'][target]
    if cfg['kind'] == 'sd':
        expected.update(cfg['firmware'])
        expected.add('config.txt')
    if profile == 'minimal':
        expected = {p for p in expected if not p.startswith('SCRIPTS/') and
                    (not p.startswith('CMDS/') or p[5:] in spec['minimal'])}
    missing = expected - files.keys()
    extra = files.keys() - expected
    if missing or (extra and profile != 'complete'):
        raise ValueError(f'{target} inventory mismatch, missing {sorted(missing)}, extra {sorted(extra)}')
    if 'startup' in files:
        loads = startup_loads(bom)
        if not files['startup'].startswith(loads):
            raise ValueError(f'{target} startup is missing deferred modules or loads them out of order')


def make(target, args, dest, work):
    cfg=spec['targets'][target]
    kind=cfg['kind']
    build=args.builds[target]
    minimal=args.profile=='minimal'
    if kind=='live64':
        files,path=live64(build)
    elif kind=='qemu':
        files,path=virtual(target,build,work,minimal)
    elif kind=='flash':
        files,path=flash(build,work,minimal)
    else:
        files=pc(build,work,minimal) if kind=='usb' else sd(target,build,args.firmware[target],work,minimal)
        if minimal:
            files={n:v for n,v in files.items() if not n.startswith('SCRIPTS/')
                   and (not n.startswith('CMDS/') or n[5:] in spec['minimal'])}
        if args.profile=='complete':
            add_games(files,args.games,target)
            if target == 'pi400' and args.pi400_wifi_firmware:
                from update_tool import wifi_files
                for name, data in wifi_files(args.pi400_wifi_firmware):
                    files['SYS/WIFI/'+name] = data
        manifest(files.items(),boot=[],boot_name='startup' if kind=='usb' else 'q9boot')
        path=usb(files,work) if kind=='usb' else fat(files,work)
    if kind!='live64' and 'CMDS/q9sh' not in files:
        raise ValueError('missing shell')
    name=f'q9-{args.version}-{target}-{args.profile}'
    suffix={'live64':'img.gz','sd':'img.gz','usb':'img.gz','flash':'bin','qemu':'tar.gz'}[kind]
    artifact=dest/(name+'.'+suffix)
    if kind=='flash':
        shutil.copyfile(path,artifact)
    else:
        with path.open('rb') as src, artifact.open('wb') as dst:
            with gzip.GzipFile(filename='',mode='wb',fileobj=dst,mtime=0,compresslevel=6) as out:
                shutil.copyfileobj(src,out)
    bom=resolve(target, wifi=target=='pi400' and not minimal,full=target=='pi400' and not minimal)
    validate_layout(bom, files, args.profile)
    report=dict(version=args.version,profile=args.profile,target=target,artifact=artifact.name,
                status='local trial, not cleared for redistribution',raw_bytes=path.stat().st_size,
                sha256=sha(artifact.read_bytes()),resident=bom['resident'],
                files={n:dict(bytes=len(v),sha256=sha(v)) for n,v in sorted(files.items())})
    (dest/(name+'.json')).write_text(json.dumps(report,indent=2)+'\n')
    print(artifact.name, len(files),'files',flush=True)
    return report


def assignments(values):
    return {k:Path(v).resolve() for k,v in (x.split('=',1) for x in values)}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version',required=True)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--target',action='append',choices=spec['targets'])
    parser.add_argument('--profile',choices=['minimal','standard','complete'],default='standard')
    parser.add_argument('--build',action='append',default=[],metavar='TARGET=PATH')
    parser.add_argument('--firmware',action='append',default=[],metavar='TARGET=PATH')
    parser.add_argument('--games',type=Path)
    parser.add_argument('--fat-size',type=int,default=128,metavar='MIB',
                        help='size of the FAT32 volume of SD images in MiB (64-16384, default 128)')
    parser.add_argument('--rbf-size',type=int,default=0,metavar='MIB',
                        help='add an unformatted RBF partition 2 of this size to SD images (format /c0 on Q9)')
    parser.add_argument('--data-size',type=int,default=0,metavar='MIB',
                        help='add an empty FAT32 partition 3 of this size to SD images (/data on the Pi 400)')
    parser.add_argument('--pi400-wifi-firmware', type=Path,
                        help='verified BCM43456 files for a complete Pi 400 image')
    args=parser.parse_args()
    if not 64<=args.fat_size<=16384:
        parser.error('--fat-size must be between 64 and 16384 MiB')
    if args.rbf_size<0 or args.rbf_size>65536:
        parser.error('--rbf-size must be between 0 and 65536 MiB')
    if args.data_size and not 64<=args.data_size<=16384:
        parser.error('--data-size must be 0 or between 64 and 16384 MiB')
    global FAT_MIB, RBF_MIB, DATA_MIB
    FAT_MIB=args.fat_size
    RBF_MIB=args.rbf_size
    DATA_MIB=args.data_size
    if not re.fullmatch('[a-zA-Z0-9][a-zA-Z0-9._-]{0,48}',args.version):
        parser.error('invalid version')
    targets=args.target or [t for t in spec['targets'] if t!='x86-64' or args.profile=='standard']
    if 'x86-64' in targets and args.profile!='standard':
        parser.error('x86-64 live USB supports the standard profile only')
    if args.pi400_wifi_firmware and ('pi400' not in targets or args.profile != 'complete'):
        parser.error('--pi400-wifi-firmware requires a complete Pi 400 image')
    if len(set(targets))!=len(targets):
        parser.error('duplicate target')
    args.builds=assignments(args.build)
    args.firmware=assignments(args.firmware)
    output=args.out.resolve()
    if output.exists():
        parser.error('use a new output directory')
    for t in targets:
        if t not in args.builds:
            parser.error('supply --build '+t+'=PATH')
        if spec['targets'][t]['kind']=='sd' and t not in args.firmware:
            parser.error('supply --firmware '+t+'=PATH')
        if args.profile=='complete' and spec['targets'][t]['kind'] in ('usb','sd') and not args.games:
            parser.error('complete desktop builds require --games with approved.json')
    output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        dest=Path(tmp)/'output'
        dest.mkdir()
        reports=[]
        for t in targets:
            with tempfile.TemporaryDirectory() as work:
                reports.append(make(t,args,dest,Path(work)))
        shutil.copyfile(here/'install.py',dest/'install.py')
        generate(dest,reports,spec)
        sources={}
        for repo in (root,tools):
            def git(*opts):
                return subprocess.check_output(['git','-C',repo,*opts],text=True).strip()
            sources[repo.name]=dict(head=git('rev-parse','HEAD'),dirty=bool(git('status','--porcelain')))
        (dest/'checkouts.json').write_text(json.dumps(sources,indent=2)+'\n')
        sums=''.join(f'{sha(p.read_bytes())}  {p.name}\n' for p in sorted(dest.iterdir()))
        (dest/'SHA256SUMS').write_text(sums)
        dest.rename(output)


if __name__=='__main__':
    main()
