#!/usr/bin/env python3
"""Exercise real read-only FAT boot adapter and kernel unpacker on fragmented media."""
from pathlib import Path
import importlib.util, os, shutil, struct, subprocess, sys, tempfile
here=Path(__file__).resolve().parents[2]
root=here.parents[2]
spec=importlib.util.spec_from_file_location('fixture',here/'tests/fatfm/manager_test.py')
fixture=importlib.util.module_from_spec(spec);spec.loader.exec_module(fixture)
bootfile=Path(sys.argv[1]).read_bytes()
image=fixture.disk_image()
first,total,fatsz=fixture.first,fixture.total,fixture.fatsz
base=(first+32+2*fatsz)*512
entry=base
image[entry:entry+11]=b'Q9BOOT     ';image[entry+11]=0x20
struct.pack_into('<H',image,entry+26,3);struct.pack_into('<I',image,entry+28,len(bootfile))
# Every other cluster is unused: verify FAT traversal, not contiguous assumptions.
clusters=list(range(3,3+2*((len(bootfile)+511)//512),2))
for i,c in enumerate(clusters):
    for fat in range(2):
        struct.pack_into('<I',image,(first+32+fat*fatsz)*512+c*4,clusters[i+1] if i+1<len(clusters) else 0x0fffffff)
    data=bootfile[i*512:(i+1)*512];off=base+(c-2)*512;image[off:off+len(data)]=data
with tempfile.TemporaryDirectory(prefix='q9-boot-') as temp:
    temp=Path(temp);exe=temp/'test';disk=temp/'disk.img'
    env=dict(os.environ)
    if sys.platform=='darwin':env['SDKROOT']=subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip()
    subprocess.run([shutil.which('clang') or 'cc','-D_POSIX_C_SOURCE=200112L','-std=c11','-O1','-g',
        '-fsanitize=address,undefined','-Wall','-Wextra','-Werror','-I'+str(here),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-idirafter',str(here/'boot'),
        '-DZEPHYR_CONFIG_OVERRIDE=fatfs_config.h',str(here/'tests/boot/boot_test.c'),str(here/'boot/sd.c'),
        str(root/'manager/fatfm/vendor/ff.c'),'-o',str(exe)],check=True,env=env)
    for mode in ('normal','backup','recover-crc','recover-boundary','recover-gap','both-bad','stage-only','corrupt-module','missing','bad-partition','oversize','truncated','read-error'):
        variant=bytearray(image)
        if mode=='corrupt-module':variant[base+512+100]^=1
        if mode=='backup':variant[entry:entry+11]=b'Q9BOOT  OLD'
        if mode.startswith('recover-') or mode in ('both-bad','stage-only'):
            # Put a separate damaged primary starting in free cluster 4. Keep the
            # fragmented chain as the verified backup (or uncommitted stage).
            variant[entry+32:entry+64]=variant[entry:entry+32]
            variant[entry+32:entry+43]=b'Q9BOOT  OLD' if mode!='stage-only' else b'Q9BOOT  NEW'
            if mode in ('recover-gap','stage-only'):
                variant[entry]=0xe5
            else:
                length=len(bootfile)
                if mode=='recover-boundary':
                    length=0
                    while True:
                        n=int.from_bytes(bootfile[length+4:length+8],'little')
                        if length+n==len(bootfile):break
                        length+=n
                struct.pack_into('<H',variant,entry+26,4)
                struct.pack_into('<I',variant,entry+28,length)
                for fat in range(2):
                    struct.pack_into('<I',variant,(first+32+fat*fatsz)*512+16,5)
                variant[base+1024:base+1536]=bootfile[:512]
                if mode!='recover-boundary':variant[base+1024+100]^=1
                if mode=='both-bad':variant[base+512+100]^=1
        if mode=='missing':variant[entry]=0
        if mode=='bad-partition':variant[450]=0x83
        if mode=='oversize':struct.pack_into('<I',variant,entry+28,0x100001)
        if mode=='truncated':
            for fat in range(2):struct.pack_into('<I',variant,(first+32+fat*fatsz)*512+3*4,0x0fffffff)
        disk.write_bytes(variant)
        subprocess.run([str(exe),str(disk),mode],check=True)
        assert disk.read_bytes()==variant
print('Read-only fragmented FAT boot and kernel validation tests passed')
