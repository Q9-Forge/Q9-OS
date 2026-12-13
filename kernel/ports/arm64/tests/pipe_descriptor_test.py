#!/usr/bin/env python3
"""Validate PIPEMAN descriptors, including every reserved/configuration field."""
from pathlib import Path
import os,struct,subprocess,sys,tempfile
root=Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.device_descriptor import build_pipe_descriptor
from q9build.module_format import seal
with tempfile.TemporaryDirectory(prefix='q9-pipe-desc-') as tmp:
    out=Path(tmp);source=out/'test.c'
    source.write_text(r'''
#include <stdio.h>
#include <stdlib.h>
#include "descriptor.h"
int main(int argc,char **argv) {
    if(argc!=3) return 1;
    unsigned char bytes[512];FILE *f=fopen(argv[1],"rb");if(!f) return 2;
    size_t n=fread(bytes,1,sizeof(bytes),f);fclose(f);
    struct q9a_module_view v={bytes,n,q9a_read32(bytes+36),q9a_read32(bytes+12)};
    struct q9a_pipe_descriptor d;
    return q9a_pipe_descriptor_parse(&v,&d)==atoi(argv[2])?0:3;
}
''')
    subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),str(source),'-o',str(out/'test')],check=True)
    original=build_pipe_descriptor({'name':'pipe','manager':'pipeman','capacity':1024})
    fixtures=[('valid',original,1)]
    for offset,fmt,value in [(0,'Q',1),(8,'H',1),(10,'H',1),(12,'H',0),(14,'H',1),
        (16,'I',88),(20,'I',160),(24,'H',0),(26,'H',1),(28,'I',1),(32,'I',1),(36,'I',1),
        (40,'I',2),(44,'I',0),(48,'I',0),(48,'I',65537),*( (i,'I',1) for i in range(52,72,4))]:
        bad=bytearray(original);struct.pack_into('<'+fmt,bad,88+offset,value)
        fixtures.append((str(offset)+'-'+str(value),seal(bad),0))
    fixtures.append(('truncated',original[:100],0))
    for name,data,expected in fixtures:
        path=out/(name+'.mod');path.write_bytes(data)
        subprocess.run([str(out/'test'),str(path),str(expected)],check=True)
print('PIPEMAN descriptor bounds, class/version, capacity, names and reserved fields passed (ASan/UBSan).')
