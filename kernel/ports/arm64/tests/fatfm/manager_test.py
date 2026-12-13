#!/usr/bin/env python3
"""Build a FAT32 fixture, exercise Q9 jobs, and independently check allocation."""
from pathlib import Path
import os, shutil, struct, subprocess, tempfile
root=Path(__file__).resolve().parents[5]
first,total,fatsz=2048,131072,1009

def disk_image():
    image=bytearray((first+total+2048)*512)
    struct.pack_into('<B3sB3sII',image,446,0,bytes(3),12,bytes(3),first,total)
    image[510:512]=b'\x55\xaa'
    boot=bytearray(512);boot[:11]=b'\xeb\x58\x90Q9TEST  '
    struct.pack_into('<HBHBHHBHHHII',boot,11,512,1,32,2,0,0,0xf8,0,32,64,first,total)
    struct.pack_into('<IHHIHH',boot,36,fatsz,0,0,2,1,6)
    boot[64]=128;boot[66]=0x29;struct.pack_into('<I',boot,67,0x51394653)
    boot[71:82]=b'Q9TEST     ';boot[82:90]=b'FAT32   ';boot[510:512]=b'\x55\xaa'
    fsinfo=bytearray(512);struct.pack_into('<I',fsinfo,0,0x41615252)
    struct.pack_into('<III',fsinfo,484,0x61417272,0xffffffff,0xffffffff)
    struct.pack_into('<I',fsinfo,508,0xaa550000)
    for off,data in [(0,boot),(1,fsinfo),(6,boot),(7,fsinfo)]:image[(first+off)*512:(first+off+1)*512]=data
    for n in range(2):struct.pack_into('<III',image,(first+32+n*fatsz)*512,0x0ffffff8,0xffffffff,0x0fffffff)
    return image

def check_fats(image):
    a=(first+32)*512;b=a+fatsz*512
    assert image[a:b]==image[b:b+fatsz*512], 'FAT copies disagree'
    count=total-32-2*fatsz
    fat=struct.unpack_from('<'+'I'*(count+2),image,a)
    referenced=set()
    def chain(start):
        seen=set();c=start
        while c<0xffffff8:
            assert 2<=c<count+2 and c not in seen and c not in referenced, 'bad or crosslinked chain'
            seen.add(c);referenced.add(c);yield c;c=fat[c]&0xfffffff
    def directory(start):
        for c in chain(start):
            offset=(first+32+2*fatsz+c-2)*512
            for off in range(offset,offset+512,32):
                e=image[off:off+32]
                if e[0]==0:return
                if e[0]==0xe5 or e[11]&8 or e[11]==15 or e[0]==46:continue
                child=(struct.unpack_from('<H',e,20)[0]<<16)|struct.unpack_from('<H',e,26)[0]
                size=struct.unpack_from('<I',e,28)[0]
                if e[11]&16:directory(child)
                elif child:assert len(list(chain(child)))*512>=size
                else:assert not size
    directory(2)
    allocated={i for i in range(2,count+2) if fat[i]&0xfffffff}
    assert allocated==referenced, 'lost clusters'

if __name__=='__main__':
    with tempfile.TemporaryDirectory(prefix='q9-fatfm-') as temp:
        temp=Path(temp);exe=temp/'test';disk=temp/'disk.img'
        cc=shutil.which('clang') or 'cc'
        env=dict(os.environ)
        if os.uname().sysname=='Darwin':env['SDKROOT']=subprocess.check_output(['xcrun','--sdk','macosx','--show-sdk-path'],text=True).strip()
        subprocess.run([cc,'-std=c11','-O2','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
            '-I'+str(root/'kernel/ports/arm64'),'-I'+str(root/'kernel/native'),'-I'+str(root/'manager/fatfm/vendor'),
            *[str(root/p) for p in ['kernel/ports/arm64/tests/fatfm/manager_test.c','manager/fatfm/fatfm.c','manager/fatfm/vendor/ff.c','manager/fatfm/vendor/ffunicode.c']],'-o',str(exe)],check=True,env=env)
        before=disk_image();disk.write_bytes(before)
        for mode in ['bad-partition','bad-bpb','oversize','bad-fat','readonly','write-error','normal','verify']:
            subprocess.run([str(exe),str(disk),mode],check=True)
        after=disk.read_bytes()
        assert after[:first*512]==before[:first*512] and after[(first+total)*512:]==before[(first+total)*512:]
        check_fats(after)
        part=temp/'partition.img';part.write_bytes(after[first*512:(first+total)*512])
        fsck=shutil.which('fsck_msdos') or shutil.which('fsck.fat')
        if fsck:subprocess.run([fsck,'-n',str(part)],check=True)
        print('FAT32 persistence, FAT copies, allocation chains and partition guards passed')
