#!/usr/bin/env python3
"""Independent idata/idref fixtures: native pointers, isolation, and rejection."""
from pathlib import Path
import os, struct, subprocess, sys
root=Path(__file__).resolve().parents[1];sys.path.insert(0,str(root))
from module_format import seal
out=root/'build/process-data-test';out.mkdir(parents=True,exist_ok=True)
cc=os.environ.get('Q9A_HOST_CC') or (subprocess.check_output(['xcrun','--find','clang'],text=True).strip() if sys.platform=='darwin' else 'cc')
source=out/'check.c'
source.write_text(r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "process_data.h"
int main(int argc,char **argv) {
    if(argc!=3) return 1;
    FILE *f=fopen(argv[1],"rb");if(!f) return 2;
    unsigned char m[1024],original[1024],a[64],b[64];size_t n=fread(m,1,sizeof(m),f);fclose(f);memcpy(original,m,n);
    Q9X_ModuleInfo info;int parsed=Q9X_ValidateModule(m,(uint32_t)n,&info)==Q9X_MODULE_OK;
    int valid=parsed && q9a_data_valid(m,&info), expected=atoi(argv[2]);
    if(valid!=expected) return 3;
    memset(a,0xa5,sizeof(a));memset(b,0xa5,sizeof(b));
    if(!valid) {
        if(parsed && q9a_data_initialize(m,&info,a,sizeof(a),0x123400000000ULL,0x567800000000ULL)) return 4;
        for(unsigned int i=0;i<sizeof(a);i++) if(a[i]!=0xa5) return 5;
        return 0;
    }
    if(q9a_data_initialize(m,&info,a,63,0,0) || q9a_data_initialize(m,&info,a,64,UINT64_MAX,0)) return 6;
    for(unsigned int i=0;i<64;i++) if(a[i]!=0xa5) return 7;
    if(!q9a_data_initialize(m,&info,a,64,0x123400000000ULL,0x567800000000ULL) ||
       !q9a_data_initialize(m,&info,b,64,0x123400000000ULL,0x987600000000ULL)) return 8;
    if(q9a_read64(a)!=0x123400000058ULL || q9a_read64(a+8)!=0x567800000010ULL ||
       q9a_read64(b)!=q9a_read64(a) || q9a_read64(b+8)!=0x987600000010ULL || q9a_read32(a+24)!=0x12345678U) return 9;
    for(unsigned int i=32;i<64;i++) if(a[i] || b[i]) return 10;
    a[24]=0;if(b[24]!=0x78 || memcmp(m,original,n)) return 11;
    return 0;
}
''')
subprocess.run([cc,'-std=c11','-Wall','-Wextra','-Werror','-DQ9X_MODULE_SYNC=0xFF79U','-I'+str(root),'-I'+str(root.parent/'kernel_x86'),'-I'+str(root.parent/'kernel_common'),str(source),str(root.parent/'kernel_common/q9k_endian.c'),str(root.parent/'kernel_common/q9k_modcheck.c'),str(root.parent/'kernel_common/q9k_string.c'),str(root.parent/'kernel_common/q9k_module.c'),'-o',str(out/'check')],check=True)
m=bytearray(192)
struct.pack_into('<HHI',m,0,0xff79,2,len(m));struct.pack_into('<I',m,12,96)
struct.pack_into('<HHHH',m,16,0x555,0x101,0x8000,1);struct.pack_into('<I',m,0x24,88)
struct.pack_into('<IIII',m,0x2c,64,16384,128,168)
m[96:104]=b'fixture\0';struct.pack_into('<II',m,128,0,32)
struct.pack_into('<QQ',m,136,88,16);struct.pack_into('<I',m,160,0x12345678)
# One code pointer at offset 0; one data pointer at offset 8; both lists terminate.
struct.pack_into('<HHHHHHHHHH',m,168,0,1,0,0,0,0,1,8,0,0)
fixtures={'good':(m,True)}
for name,offset,fmt,value in [
    ('idata-header',0x34,'I',80),('idref-bounds',0x38,'I',400),
    ('init-overflow',132,'I',65),('init-offset-overflow',128,'I',65),
    ('fixup-bss',172,'H',56),('fixup-unaligned',172,'H',1),
    ('duplicate-code-data',182,'H',0),('code-target',136,'Q',129),
    ('data-target',144,'Q',65),('oversized-group',170,'H',65535),
    ('missing-terminator',186,'H',1),('duplicate-within-list',170,'H',2),
    ('data-bias',0x44,'I',1),('code-bias',0x48,'I',1),
    ('data-too-large',0x2c,'I',0x1000001)]:
    bad=bytearray(m);struct.pack_into('<'+fmt,bad,offset,value);fixtures[name]=(bad,False)
for name,(data,valid) in fixtures.items():
    path=out/(name+'.mod');path.write_bytes(seal(data))
    subprocess.run([str(out/'check'),str(path),'1' if valid else '0'],check=True)
    print('PASS process data '+name)
