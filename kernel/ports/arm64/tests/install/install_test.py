#!/usr/bin/env python3
"""Real Mac protocol + receiver + FAT manager, with independent disk verification."""
from pathlib import Path
import importlib.util, os, shutil, struct, subprocess, sys, tempfile, zlib
here=Path(__file__).resolve().parents[2];root=here.parents[2]
sys.path.insert(0,str(here/'pi400/native'))
tools=Path(os.environ.get('Q9_TOOLS_ROOT',root.parent/'Q9-Tools')).resolve()
import install_tool
from install_tool import InstallSerial, install, plan
from update_tool import package
spec=importlib.util.spec_from_file_location('fixture',here/'tests/fatfm/manager_test.py')
fixture=importlib.util.module_from_spec(spec);spec.loader.exec_module(fixture)
first,total,fatsz=fixture.first,fixture.total,fixture.fatsz
base=(first+32+2*fatsz)*512
old=b'previous bootfile'
def seed():
    image=fixture.disk_image()
    def entry(at,name,cluster,size,attr):
        image[at:at+11]=name;image[at+11]=attr
        struct.pack_into('<H',image,at+26,cluster);struct.pack_into('<I',image,at+28,size)
    entry(base,b'Q9BOOT     ',3,len(old),32)
    entry(base+32,b'CMDS       ',4,0,16)
    entry(base+1024,b'.          ',4,0,16);entry(base+1056,b'..         ',0,0,16)
    image[base+512:base+512+len(old)]=old
    for fat in range(2):
        for c in (3,4):struct.pack_into('<I',image,(first+32+fat*fatsz)*512+c*4,0xfffffff)
    return image

def files(image):
    fat=first*512+32*512
    def chain(c):
        out=bytearray();seen=set()
        while c<0xffffff8:
            assert 2<=c<total and c not in seen;seen.add(c)
            out+=image[base+(c-2)*512:base+(c-1)*512]
            c=struct.unpack_from('<I',image,fat+c*4)[0]&0xfffffff
        return out
    result={}
    def walk(c,parent):
        parts={};data=chain(c)
        for at in range(0,len(data),32):
            e=data[at:at+32]
            if not e[0]:break
            if e[0]==229:parts={};continue
            if e[11]==15:
                parts[e[0]&31]=bytes(e[1:11]+e[14:26]+e[28:32]);continue
            if parts:
                name=b''.join(parts[n] for n in sorted(parts)).decode('utf-16le').split('\0')[0].rstrip('\uffff');parts={}
            else:
                name=e[:8].decode().rstrip();ext=e[8:11].decode().rstrip()
                if ext:name+='.'+ext
            if name in ('.','..') or e[11]&8:continue
            child=(struct.unpack_from('<H',e,20)[0]<<16)|struct.unpack_from('<H',e,26)[0]
            path=(parent+name).lower()
            if e[11]&16:walk(child,path+'/')
            else:result[path]=bytes(chain(child)[:struct.unpack_from('<I',e,28)[0]]) if child else b''
    walk(2,'');return result

class Pipe(InstallSerial):
    def __init__(self,p):self.p=p;self.fd=p.stdout.fileno();self.buffer=bytearray()
    def write(self,data):self.p.stdin.write(data);self.p.stdin.flush()

with tempfile.TemporaryDirectory(prefix='q9-install-') as tmp:
    tmp=Path(tmp);exe=tmp/'test';disk=tmp/'disk.img'
    env=dict(os.environ)
    if sys.platform=='darwin':env['SDKROOT']=subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip()
    subprocess.run([shutil.which('clang') or 'cc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-DQ9_INSTALL_TEST','-I'+str(here),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-I'+str(root/'include'),'-I'+str(here/'tests/install'),
        str(here/'tests/install/install_test.c'),'-DQ9_INSTALL_IMAGE="q9pi400.img"',str(tools/'SYSTEM/usbinstall/usbinstall.c'),
        str(root/'manager/fatfm/fatfm.c'),str(root/'manager/fatfm/vendor/ff.c'),
        str(root/'manager/fatfm/vendor/ffunicode.c'),'-o',str(exe)],check=True,env=env)
    bad_names = {'bad-name':'CMDS/../bad', 'bad-subdir':'GAMES/sub/file.z3',
                 'bad-type':'GAMES/test.cmd', 'bad-path':'GAMES/../test.z3',
                 'bad-empty':'GAMES/.z3', 'bad-long':'GAMES/'+'a'*25+'.z3'}
    bad_names.update({'font-path':'SYS/FONTS/../a.fnt','font-empty':'SYS/FONTS/.fnt',
                      'font-type':'SYS/FONTS/font.cmd','font-long':'SYS/FONTS/'+'x'*25+'.fnt'})
    bad_names.update({'old-startup':'SYS/startup','agi-empty':'GAMES/.agi','agi-path':'GAMES/../bad.agi',
                      'agi-long':'GAMES/'+'a'*25+'.agi'})
    bad_names.update({'script-subdir':'SCRIPTS/sub/file','script-traversal':'SCRIPTS/../bad',
                      'script-empty':'SCRIPTS/','script-long':'SCRIPTS/'+'a'*25})
    oversize={'large-agi':'00200001 00000000 GAMES/test.agi',
              'large-z3':'00100001 00000000 GAMES/test.z3',
              'large-cmd':'00100001 00000000 CMDS/test'}
    for mode in ('normal','games','unchanged','same-size-changed','boot-handoff','crc-error','disk-error','commit-error','truncated',*bad_names,*oversize):
        disk.write_bytes(seed())
        p=subprocess.Popen([str(exe),str(disk),mode],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        link=Pipe(p)
        try:
            if mode=='normal':
                items=plan(sys.argv[1]);messages=[];install(link,items,progress=messages.append)
                for name,data in items:
                    assert f'Uploading {name}: 0%' in messages
                    assert f'Uploading {name}: 100%' in messages
                    assert messages.index(f'Uploading {name}: 100%')<messages.index(f'Installed {name}')
            elif mode=='games':
                items=[('GAMES/raakatu.z3',b'\x03'+bytes(22527)),('GAMES/beacon.z3',b'\x03'+bytes(2559))]
                items.append(('GAMES/bayou.agi',b'Q9AGI'+bytes(0x1b0000)))
                items.append(('SCRIPTS/countchocula',b'display 0c\r'))
                assert install(link,items+items,progress=lambda s:None)==len(items)
            elif mode=='unchanged':
                messages=[]
                assert install(link,[('q9boot',old)],package(bytes.fromhex('df4f03d5')+bytes(60)),progress=messages.append)==0
                assert 'Unchanged: q9boot' in messages and not any(m.startswith('Uploading ') for m in messages)
            elif mode=='same-size-changed':
                items=[('q9boot',b'X'*len(old))]
                assert install(link,items,progress=lambda s:None)==1
            elif mode=='boot-handoff':
                packet=package(bytes.fromhex('df4f03d5')+bytes(60))
                calls=[];original=install_tool.transfer
                install_tool.transfer=lambda connection,payload:calls.append((connection,payload))
                try:install(link,[('q9boot',b'new boot bytes')],packet,progress=lambda s:None)
                finally:install_tool.transfer=original
                assert calls==[(link,packet)]
            elif mode in ('disk-error','commit-error'):
                try:install(link,[('q9boot',b'new boot bytes')],progress=lambda s:None)
                except ValueError:pass
                else:raise AssertionError('failure not reported')
            else:
                link.write(b'HELLO\r');link.expect(b'Q9INSTALL READY 4')
                if mode in oversize:
                    link.write(f'FILE {oversize[mode]}\r'.encode())
                elif mode in bad_names:
                    link.write(f'FILE 00000001 00000000 {bad_names[mode]}\r'.encode())
                else:
                    link.write(b'FILE 00000004 00000000 q9boot\r');link.expect(b'Q9INSTALL SEND')
                    if mode=='crc-error':
                        link.write(b'00000000\r');link.acknowledge('q9boot',100)
                if mode!='truncated':
                    try:link.expect(b'Q9INSTALL INSTALLED')
                    except ValueError:pass
                    else:raise AssertionError('invalid input accepted')
        finally:
            p.stdin.close();code=p.wait(timeout=20);errors=p.stderr.read().decode()
        assert code==(0 if mode in ('games','normal','unchanged','same-size-changed','boot-handoff') else 1),(mode,code,errors)
        after=disk.read_bytes();fixture.check_fats(after);actual=files(after)
        if mode in ('normal','same-size-changed'):
            if mode=='normal':
                for font in (root/'driver/video/winman/fonts').glob('*.fnt'):
                    assert actual['sys/fonts/'+font.name]==font.read_bytes()
                    group = {'console':'c8', 'jet':'c9', 'plex':'ca', 'vt323':'cb'}[font.stem]
                    assert len(font.read_bytes()) == 81953
                    assert actual['scripts/f'+font.stem] == (
                        f'merge /dd/SYS/FONTS/{font.name}\rdisplay 1b 3a {group} 00\r').encode()
                arrow=actual['sys/cursors/arrow.cur']
                assert arrow[:11]==struct.pack('>5B3H',27,0x2b,204,1,0x86,16,24,96) and len(arrow)==107
                resize=actual['sys/cursors/resize.cur']
                assert resize[:11]==struct.pack('>5B3H',27,0x2b,204,2,0x86,16,16,64) and len(resize)==75
                assert len(actual['sys/cursors/edges.cur'])==225
                assert 'sys/startup' not in actual
                assert actual['startup']==b'merge /dd/SYS/FONTS/console.fnt >/term\rmerge /dd/SYS/CURSORS/arrow.cur >/term\rmerge /dd/SYS/CURSORS/resize.cur >/term\rmerge /dd/SYS/CURSORS/edges.cur >/term\rq9sh <>>>/t0 &\r'
                for script in (here.parents[2]/'tools/image/common/windows').glob('w*'):
                    data=actual['scripts/'+script.name]
                    assert data==script.read_bytes().replace(b'\n',b'\r') and data.endswith(b'\r')
            for name,data in items:assert actual[name.lower()]==data,name
            assert actual['q9boot.old']==old
        elif mode=='games':
            assert actual=={'q9boot':old, **{name.lower():data for name,data in items}}
        elif mode=='boot-handoff':
            assert actual['q9boot']==b'new boot bytes'
        else:
            assert actual['q9boot']==old,(mode,actual.keys())
            if mode in ('unchanged','crc-error','truncated',*bad_names):assert after==seed()
        print('PASS',mode)
print('USB SD installer protocol, FAT writes/readback, backups and failure handling passed')
