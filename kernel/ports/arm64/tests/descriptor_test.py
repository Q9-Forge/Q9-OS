#!/usr/bin/env python3
"""Native descriptor and SCF options: structural rejection and real behavior."""
from pathlib import Path
import json
import os
import struct
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.device_descriptor import build_descriptor
from q9build.module_format import seal
out = root/'build/descriptor-test'; out.mkdir(parents=True, exist_ok=True)
cc = os.environ.get('Q9A_HOST_CC') or (subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip() if sys.platform == 'darwin' else 'cc')
source = out/'check.c'
source.write_text(r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi.h"
#include "descriptor.h"
#include "module_format.h"
int q9a_ioman_start(void *, size_t, const struct q9a_io_dependencies *, struct q9a_io_ops *);
static int links;
static int allocation_failure=-1;
static void *allocations[64];
static void *allocate(size_t size) {
    if(!allocation_failure) return 0;
    if(allocation_failure>0) allocation_failure--;
    void *p=calloc(1,size);
    if(p) for(unsigned int i=0;i<64;i++) if(!allocations[i]) { allocations[i]=p;return p; }
    return p;
}
static void release(void *p,size_t size) {
    (void)size;
    for(unsigned int i=0;i<64;i++) if(allocations[i]==p) { allocations[i]=0;free(p);return; }
    abort();
}

static int no_link(void *ctx, const char *name, unsigned int type, struct q9a_module_view *view)
{ (void)ctx; (void)name; (void)type; (void)view; links++; return -221; }
static void no_unlink(void *ctx, const struct q9a_module_view *view) { (void)ctx; (void)view; }
int q9a_scf_start(void *, size_t, const struct q9a_char_ops *, const struct q9a_scf_path_options *, const struct q9a_scf_lu_options *, struct q9a_file_ops *);
struct stream { const unsigned char *input; unsigned int offset, length, used; unsigned char output[4096]; unsigned spans; };
static int input(void *ctx) { struct stream *s = ctx; return s->offset < s->length ? s->input[s->offset++] : -1; }
static void output(void *ctx, unsigned char c) { struct stream *s = ctx; if (s->used < sizeof(s->output)) s->output[s->used++] = c; }
static void output_span(void *ctx, const unsigned char *bytes, unsigned count) {
    struct stream *s=ctx;
    if (!count || count > sizeof(s->output)-s->used) abort();
    memcpy(s->output+s->used,bytes,count);
    s->used+=count;
    s->spans++;
}
int main(int argc, char **argv) {
    if (argc != 3) return 1;
    unsigned char image[4096]; FILE *f = fopen(argv[1], "rb"); if (!f) return 2;
    size_t n = fread(image, 1, sizeof(image), f); fclose(f);
    struct q9a_module_view view = {image, n, q9a_read32(image+36), q9a_read32(image+12)};
    struct q9a_descriptor d;
    int valid = q9a_module_integrity(image, n) && q9a_descriptor_parse(&view, &d) && q9a_descriptor_bindings(&view, &d);
    if (valid != atoi(argv[2])) return 3;
    if (!valid) return 0;
    /* IOMan init/fork must not consult any terminal configuration or module. */
    void *iostate = malloc(Q9A_IO_STATE_SIZE); if (!iostate) return 12;
    struct q9a_io_dependencies deps = {.allocate=allocate,.release=release,.path_limit=64,.link_module = no_link, .unlink_module = no_unlink};
    struct q9a_io_ops io;
    if (q9a_ioman_start(iostate, Q9A_IO_STATE_SIZE, &deps, &io) || links || io.fork(iostate, 1, 0, "/dd", 0) || links) return 13;
    /* Expansion failures must preserve every existing per-process record. */
    for(uint32_t pid=2;pid<=16;pid++) if(io.fork(iostate,pid,1,0,0)) return 30;
    allocation_failure=0;
    if(io.fork(iostate,17,1,0,0)!=-207) return 31;
    allocation_failure=1; /* Index expansion succeeds; descriptor allocation fails. */
    if(io.fork(iostate,17,1,0,0)!=-207) return 32;
    allocation_failure=-1;
    for(uint32_t pid=17;pid<=20;pid++) if(io.fork(iostate,pid,1,0,0)) return 33;
    for(uint32_t pid=2;pid<=20;pid++) {
        struct q9a_directories dirs;
        struct q9a_io_request get={.service=Q9A_DIRECTORIES,.pid=pid,.buffer=(uintptr_t)&dirs,.count=sizeof(dirs)};
        if(io.dispatch(iostate,&get) || strcmp(dirs.data,"/dd") || strcmp(dirs.execution,"/dd")) return 34;
        io.exit(iostate,pid);
    }
    if(io.fork(iostate,2,1,0,0)) return 35;
    io.exit(iostate,2);
    struct q9a_io_request open = {.service = 0x84, .pid = 1, .buffer = (uintptr_t)"/term", .argument = 1};
    if (io.dispatch(iostate, &open) != -221 || links != 1) return 14;
    io.exit(iostate, 1); free(iostate);
    unsigned int retained=0;
    for(unsigned int i=0;i<64;i++) if(allocations[i]) { retained++;free(allocations[i]);allocations[i]=0; }
    if(retained!=1) return 36; /* Only the expanded PID pointer table survives. */
    if (strcmp(d.manager,"scf") || strcmp(d.driver,"scpl011") || d.device.port != 0x09000000 || d.device.irq != 33) return 4;
    void *state = malloc(Q9A_SCF_STATE_SIZE); if (!state) return 5;
    struct stream stream = {0}; struct q9a_char_ops driver = {Q9A_IO_ABI, &stream, input, output, 0, 0, 0};
    struct q9a_file_ops ops;
    if (q9a_scf_start(state, Q9A_SCF_STATE_SIZE, &driver, &d.path, &d.unit, &ops) || ops.open(state, 0, 3)) return 6;
    unsigned char bytes[32]; stream.input = (const unsigned char *)"ab\bcd\r"; stream.length = 6;
    if (ops.read(state, 0, bytes, sizeof(bytes), 1) != 4 || memcmp(bytes,"acd\r",4) ||
        stream.used != 9 || memcmp(stream.output,"ab\b \bcd\r\n",9)) return 7;
    /* Fresh per-path defaults: no echo, uppercase, remapped DELINE and EOR. */
    d.path.pd_echo = 0; d.path.pd_case = 255; d.path.pd_alf = 0;
    if (q9a_scf_start(state, Q9A_SCF_STATE_SIZE, &driver, &d.path, &d.unit, &ops) || ops.open(state, 0, 3)) return 8;
    stream.offset = stream.used = 0; stream.input = (const unsigned char *)"bad\025ok\r"; stream.length = 7;
    if (ops.read(state, 0, bytes, sizeof(bytes), 1) != 3 || memcmp(bytes,"OK\r",3) || stream.used) return 9;
    if (ops.write(state, 0, "hi\rignored", 10, 1) != 3 || stream.used != 3 || memcmp(stream.output,"HI\r",3)) return 10;
    stream.used = 0;
    if (ops.write(state, 0, "a\0b", 3, 0) != 3 || memcmp(stream.output,"a\0b",3)) return 11;
    struct q9a_scf_path_options before, after, edit;
    if (ops.getstat(state, 0, 0, &before, sizeof(before)) || before.pd_echo || !before.pd_case) return 15;
    edit = before; edit.pd_echo = 255; edit.pd_case = 0;
    if (ops.setstat(state, 0, 0, &edit, sizeof(edit)) || ops.getstat(state, 0, 0, &after, sizeof(after)) ||
        !after.pd_echo || after.pd_case) return 16;
    before = after;
    edit = before; edit.pd_pause = 255;
    if (ops.setstat(state, 0, 0, &edit, sizeof(edit)) != -225 || ops.getstat(state, 0, 0, &after, sizeof(after)) ||
        memcmp(&before, &after, sizeof(before))) return 17;
    edit = before; edit.pd_eorch = 10;
    if (ops.setstat(state, 0, 0, &edit, sizeof(edit)) != -225 ||
        ops.getstat(state, 0, 0, &edit, sizeof(edit)-1) != -225 ||
        ops.setstat(state, 0, 0, 0, sizeof(edit)) != -225 ||
        ops.getstat(state, 0, 99, &edit, sizeof(edit)) != -208) return 18;
    if (ops.open(state, 1, 3) || ops.getstat(state, 1, 0, &after, sizeof(after)) || after.pd_echo || !after.pd_case) return 19;
    /* Separate opens share one input unit; partial ReadLn cannot be stolen. */
    if (ops.open(state, 2, 3)) return 20;
    stream.offset=0; stream.input=(const unsigned char *)"ab\r"; stream.length=2;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=Q9A_IO_AGAIN ||
        ops.read(state,2,bytes,sizeof(bytes),1)!=Q9A_IO_AGAIN || stream.offset!=2) return 21;
    stream.length=3;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=3 || memcmp(bytes,"ab\r",3)) return 22;
    stream.offset=0; stream.input=(const unsigned char *)"x"; stream.length=1;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=Q9A_IO_AGAIN) return 23;
    ops.cancel(state,0);
    stream.offset=0; stream.input=(const unsigned char *)"ok\r"; stream.length=3;
    if (ops.read(state,2,bytes,sizeof(bytes),1)!=3 || memcmp(bytes,"OK\r",3)) return 24;
    stream.offset=0; stream.input=(const unsigned char *)"bad\003"; stream.length=4;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=Q9A_IO_INTR) return 25;
    stream.offset=0; stream.input=(const unsigned char *)"fresh\r\nnext\r"; stream.length=12;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=6 || memcmp(bytes,"fresh\r",6) ||
        ops.read(state,0,bytes,sizeof(bytes),1)!=5 || memcmp(bytes,"next\r",5)) return 26;
    stream.offset=0; stream.input=(const unsigned char *)"\005"; stream.length=1;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=Q9A_IO_QUIT) return 27;
    /* Save, raw, transfer every possible byte, then restore this open only. */
    unsigned char binary[256], received[256];
    for (unsigned i=0;i<256;++i) binary[i]=i;
    if (ops.getstat(state,0,0,&before,sizeof before) || before.pd_intr!=3 || before.pd_quit!=5) return 38;
    edit=before; edit.pd_intr=edit.pd_quit=edit.pd_echo=edit.pd_case=edit.pd_alf=0;
    if (ops.setstat(state,0,0,&edit,sizeof edit)) return 39;
    stream=(struct stream){.input=binary,.length=256};
    if (ops.read(state,0,received,256,0)!=256 || memcmp(received,binary,256) || stream.used) return 40;
    if (ops.getstat(state,2,0,&after,sizeof after) || after.pd_intr!=3 || after.pd_quit!=5) return 41;
    if (ops.setstat(state,0,0,&before,sizeof before)) return 42;
    stream=(struct stream){.input=binary+3,.length=1};
    if (ops.read(state,0,received,1,0)!=Q9A_IO_INTR) return 43;
    /* Echo must still be immediate on a span-capable terminal. */
    stream=(struct stream){.input=(const unsigned char *)"a",.length=1};
    d.path.pd_echo=255; d.path.pd_alf=255; d.path.pd_nulls=2;
    driver.write_span=output_span;
    if (q9a_scf_start(state,Q9A_SCF_STATE_SIZE,&driver,&d.path,&d.unit,&ops) || ops.open(state,0,3)) return 37;
    if (ops.read(state,0,bytes,sizeof(bytes),1)!=Q9A_IO_AGAIN || stream.used!=1 ||
        stream.output[0]!='A' || stream.spans) return 38;
    ops.cancel(state,0);
    stream.used=0;
    if (ops.write(state,0,"hi\rignored",10,1)!=3 || stream.spans!=1 || stream.used!=6 ||
        memcmp(stream.output,"HI\r\n\0\0",6)) return 39;
    if (ops.write(state,0,"",0,0) || ops.write(state,0,"",0,1) || stream.spans!=1) return 40;
    unsigned char longline[2050];
    memset(longline,'x',sizeof(longline)); longline[2047]=13;
    stream.used=stream.spans=0;
    if (ops.write(state,0,longline,sizeof(longline),1)!=2048 || stream.spans!=3 || stream.used!=2051 ||
        memcmp(stream.output+2047,"\r\n\0\0",4)) return 41;
    for (unsigned i=0;i<2047;i++) if(stream.output[i]!='X') return 42;
    stream.used=stream.spans=0;
    longline[4]=0;
    if (ops.write(state,0,longline,sizeof(longline),0)!=sizeof(longline) ||
        stream.spans!=1 || stream.used!=sizeof(longline) || memcmp(stream.output,longline,sizeof(longline))) return 43;
    free(state); return 0;
}
''')
subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'), str(source),
                str(root.parents[2]/'manager/scf/scf_common/native.c'),
                str(root.parents[2]/'ioman/native/ioman.c'),
                str(root.parents[2]/'ioman/core/q9ioman.c'), '-o', str(out/'check')], check=True)
config = json.loads((root.parents[2]/'driver/scf/scpl011/desc/term.json').read_text())
base = build_descriptor(config)
bound_config=dict(config,bindings={'input':{'module':'testinput','memory_limit':1073741824},
                                  'output':{'module':'testoutput'},'mirror':{'module':'testmirror'}})
bound=build_descriptor(bound_config)
window=build_descriptor(dict(bound_config,window=json.loads((root/'pi400/native/term.json').read_text())['window']))
selector=build_descriptor(dict(bound_config,candidates=['w2','w3','w4']))
fixtures = {'good': base, 'bindings': bound, 'window': window, 'selector': selector}
for label,delta in [('type',0),('width',3),('color',6)]:
    bad=bytearray(window)
    bad[struct.unpack_from('<I',window,88+68)[0]+72+delta]=99
    fixtures['bad-window-'+label]=seal(bad)
for label,offset in [('offset',28),('count',32)]:
    bad=bytearray(selector)
    struct.pack_into('<I',bad,88+offset,len(selector))
    fixtures['bad-selector-'+label]=seal(bad)
extension=struct.unpack_from('<I',bound,88+68)[0]
for name, offset, value in [('binding-version',extension,99),('binding-count',extension+4,5),
                          ('binding-name',extension+8,len(bound)),('binding-reserved',extension+12,1),
                          ('binding-range',88+68,len(bound)-4)]:
    m=bytearray(bound);struct.pack_into('<I',m,offset,value);fixtures[name]=seal(m)
for name, offset, value in [('version',128,2),('size',132,0),('path-bounds',136,len(base)),
                            ('unit-bounds',140,len(base)),('manager-bounds',104,len(base)),('driver-bounds',108,len(base)),
                            ('class',112,2),('unit-number',96,1),('bad-map',168,99)]:
    m = bytearray(base); struct.pack_into('<I',m,offset,value); fixtures[name] = seal(m)
for name, offset in [('unsupported-page-pause',690),('unsafe-string',176),('unsupported-flow',729)]:
    m=bytearray(base); m[offset]=1; fixtures[name]=seal(m)
for name, data in fixtures.items():
    path=out/(name+'.mod');path.write_bytes(data)
    subprocess.run([str(out/'check'), str(path), '1' if name in ('good','bindings','window','selector') else '0'],check=True)
    print('PASS descriptor '+name)
