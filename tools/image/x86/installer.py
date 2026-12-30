"""Create a separate, RAM-rooted Q9 installer USB without accessing hardware."""
from pathlib import Path
import argparse
import os
import shutil
import struct
import subprocess
import sys
from serial_install import validate
import zlib

here=Path(__file__).resolve().parent
repo=here.parents[2]
sys.path.insert(0,str(repo/'packaging'))
from release import resolve, boot_names
from inventory import startup_loads
from procedures import startup
from distribution import PC_FILES, desktop, APPLICATIONS
from sync_protocol import compress, check_path
from internal_boot import build
from live_disk import live_disk
from build_dist import graphics
from q9build.bom import expand


def payload(target, work, native, loader_only):
    image=(target/'q9-usb.img').read_bytes()
    stub,bios=build(image,native64=native)
    stream=(target/'q9boot').read_bytes()
    header,blocks=validate(image)
    if b''.join(blocks)[0x210000:int.from_bytes(header[12:16],'little')]!=stream:
        raise ValueError('Target USB and q9boot do not match')
    if native:
        root=target/'rootfs/Q9X64'
        bom=resolve('x86-64-disk')
        if boot_names(stream)!=bom['resident'] or (root/'q9boot').read_bytes()!=stream:
            raise ValueError('Expected the standard disk profile')
        files={'Q9X64/'+n:(root/n).read_bytes() for n in bom['files']}
        if files['Q9X64/startup']!=startup(serial=False,before=startup_loads(bom)):
            raise ValueError('Expected stock startup without local settings')
    else:
        if (target/'recovery-only.json').exists() or boot_names(stream)!=['kernel',*expand('x86','boot')]:
            raise ValueError('Expected a SATA-capable PC build')
        graphics(target,work/'graphics')
        names=[p[5:] for p in resolve('x86')['files'] if p.startswith('CMDS/')]
        files={'CMDS/'+n:((work/'graphics' if n in APPLICATIONS else target/'cmds')/n).read_bytes()
               for n in names}
        files.update({k:v.read_bytes() if isinstance(v,Path) else v for k,v in desktop(names).items()})
        files.update(PC_FILES)
        files['q9boot']=stream
    # BIOS files remain allocated while their sector map is active. Put the
    # ready marker last so a partial fresh tree cannot be selected.
    prefix='Q9X64/' if native else ''
    ready=prefix+'SYS/q9ready'
    if loader_only:
        bios = {'q9hdbios.sys': bios['q964bios.sys'], 'q9hdram.sys': bios['q964ram.sys']}
        files = {name: data for name, data in files.items()
                 if name == prefix+'q9boot' or name.startswith(prefix+'SYS/FONTS/')}
        files = {**bios, **files}
    else:
        files = {**bios, **files}
        files[ready] = files.pop(ready)
    data=bytearray()
    for path,raw in files.items():
        check_path(path)
        if len(path)>87 or len(Path(path).name)>53 or not 0<len(raw)<=2097152:
            raise ValueError(path)
        packed=compress(raw)
        data+=struct.pack('<88sIII',path.encode(),len(raw),len(packed),zlib.crc32(raw))+packed
    return stub,data,len(files)


def make(recovery,target,out,native,loader_only=False):
    if out.exists():
        raise ValueError('Use a new destination')
    out.mkdir(parents=True)
    import json,hashlib
    for name in ('q9boot','q9boot.elf'):
        src=recovery/name
        if hashlib.sha256(src.read_bytes()).hexdigest()!=json.loads((recovery/'recovery-only.json').read_text())[name]:
            raise ValueError('Expected RAM-only recovery build')
        shutil.copyfile(src,out/name)
    stub,data,count=payload(target,out,native,loader_only)
    if len(data)>1900000:
        raise ValueError(f'{len(data)} bytes of payload, check local LZ4 availability')
    (out/'install_stub.h').write_text('static const unsigned char install_stub[440]={'+
        ','.join(map(str,stub))+'};\n'+
        f'#define PACKAGE_CRC {zlib.crc32(data)}U\n#define PACKAGE_COUNT {count}\n'+
        f'#define INSTALL_BITS {64 if native else 32}\n'
        f'#define INSTALL_LOADER_ONLY {int(loader_only)}\n')
    env=dict(os.environ,CC='clang',LD='ld.lld',Q9_INSTALL_INCLUDE=str(out),OUT=str(out/'ahci'))
    subprocess.run(['sh',here/'build_block.sh','rbahci'],check=True,env=env)
    subprocess.run(['sh',repo/'manager/fatfm/service/build.sh',out/'fatfm',recovery/'kernel/q9x86_modfix'],
                   check=True,env=env)
    subprocess.run(['sh',here/'build_commands.sh'],env=dict(env,OUT=str(out/'cmds')),check=True)
    old=(out/'q9boot').read_bytes()
    updated=bytearray()
    for n in boot_names(old):
        length=int.from_bytes(old[4:8],'little')
        new={'rbahci':out/'ahci/rbahci','fatfm':out/'fatfm/fatfm'}.get(n)
        updated.extend(new.read_bytes() if new else old[:length])
        old=old[length:]
    if boot_names(updated)!=boot_names((out/'q9boot').read_bytes()):
        raise ValueError('Unexpected installer modules')
    (out/'q9boot').write_bytes(updated)
    for name in ('cfg/rbram','rbata/rbata'):
        (out/name).parent.mkdir()
        shutil.copyfile(recovery/name,out/name)
    disk={'CMDS/'+n:(recovery/'cmds'/n).read_bytes() for n in
          ('q9sh','dir','list','reboot','diskinfo','q9format','mdir','mfree')}
    disk.update({'CMDS/install':(out/'cmds/install').read_bytes(),'SYS/system.pak':data,
                 'startup':b'q9sh <>>>/t0 &\r'})
    live_disk(out,disk)
    print(f'Created {INSTALL_LABEL[native]} installer with {count} files, {len(data)} packed bytes')


INSTALL_LABEL={False:'x86',True:'x86-64'}
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recovery',type=Path)
    parser.add_argument('target',type=Path)
    parser.add_argument('out',type=Path)
    parser.add_argument('--native64',action='store_true')
    parser.add_argument('--1080p-loader', dest='loader_only', action='store_true',
                        help='Upgrade an existing native installation and retain any prior system rollback')
    args=parser.parse_args()
    if args.loader_only and not args.native64:
        parser.error('--1080p-loader requires --native64')
    make(args.recovery.resolve(),args.target.resolve(),args.out.resolve(),args.native64,args.loader_only)
