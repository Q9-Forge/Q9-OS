#!/usr/bin/env python3
"""Build a FAT32 fixture, exercise Q9 jobs, and independently check allocation."""
from pathlib import Path
import sys, os, shutil, struct, subprocess, tempfile
root=Path(__file__).resolve().parents[5]
sys.path.insert(0,str(root/'kernel/tests'))
from fat_fixture import first,total,fatsz,disk_image,check_fats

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
        for mode in ['bad-partition','bad-bpb','oversize','bad-fat','hint-valid','hint-zero','hint-invalid',
                     'hint-signature','hint-dirty','changed','readonly','write-error','normal','verify']:
            subprocess.run([str(exe),str(disk),mode],check=True)
        after=disk.read_bytes()
        assert after[:first*512]==before[:first*512] and after[(first+total)*512:]==before[(first+total)*512:]
        check_fats(after)
        part=temp/'partition.img';part.write_bytes(after[first*512:(first+total)*512])
        fsck=shutil.which('fsck_msdos') or shutil.which('fsck.fat')
        if fsck:subprocess.run([fsck,'-n',str(part)],check=True)
        print('FAT32 persistence, FAT copies, allocation chains and partition guards passed')
