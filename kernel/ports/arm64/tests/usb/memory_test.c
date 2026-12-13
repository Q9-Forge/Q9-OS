#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../../core/fdt/memory.h"
static unsigned char blob[4096];static unsigned pos;
static void word(unsigned at,unsigned v) { blob[at]=v>>24;blob[at+1]=v>>16;blob[at+2]=v>>8;blob[at+3]=v; }
static void emit(unsigned v) { word(pos,v);pos+=4; }
static void begin(const char *s) { emit(1);unsigned n=strlen(s)+1;memcpy(blob+pos,s,n);pos=(pos+n+3)&~3U; }
static void prop(unsigned name,unsigned a,unsigned b,unsigned c,unsigned d,unsigned len) {
    emit(3);emit(len);emit(name);if(len>=4)emit(a);if(len>=8)emit(b);if(len>=12)emit(c);if(len>=16)emit(d);
}
static unsigned fixture(void) {
    memset(blob,0,sizeof(blob));pos=80;
    begin("");prop(0,2,0,0,0,4);prop(15,2,0,0,0,4);
    begin("memory@0");prop(27,0,0,0,0x80000000,16);emit(2);
    begin("memory@100000000");prop(27,1,0,0,0x40000000,16);emit(2);
    begin("reserved-memory");prop(0,2,0,0,0,4);prop(15,2,0,0,0,4);prop(31,0,0,0,0,0);
    begin("framebuffer@20000000");prop(27,0,0x20000000,0,0x1000000,16);emit(2);emit(2);emit(2);emit(9);
    unsigned strings=pos;const char names[]="#address-cells\0#size-cells\0reg\0ranges\0";
    memcpy(blob+pos,names,sizeof(names));pos+=sizeof(names);
    word(0,0xd00dfeed);word(4,pos);word(8,80);word(12,strings);word(16,40);word(20,17);word(24,16);word(32,sizeof(names));word(36,strings-80);
    word(44,0x10000000);word(52,0x2000000); /* reserve map, then zero terminator */
    return pos;
}
static int contains(struct q9_memory_map *m,uint64_t a) {
    for(unsigned i=0;i<m->count;i++) if(a>=m->range[i].start && a<m->range[i].end) return 1;return 0;
}
int main(void) {
    struct q9_memory_map m;unsigned size=fixture();
    assert(q9_memory_parse(blob,size,&m));assert(m.discovered==0xc0000000ULL);
    assert(contains(&m,0x100000000ULL));assert(!contains(&m,0x10000000));assert(!contains(&m,0x20ffffff));assert(contains(&m,0x21000000));
    assert(q9_memory_exclude(&m,0,0x1000000));assert(!contains(&m,0xffffff));assert(contains(&m,0x1000000));
    assert(q9_memory_exclude(&m,0xfc000000,UINT64_MAX-0xfc000000));assert(!contains(&m,0x100000000ULL));
    for(unsigned n=0;n<size;n++) assert(!q9_memory_parse(blob,n,&m));
    word(36,0xffffffff);assert(!q9_memory_parse(blob,size,&m));fixture();
    word(44,0xffffffff);word(40,0xffffffff);assert(!q9_memory_parse(blob,size,&m));
    /* Mutated untrusted firmware headers and structure must remain bounds-safe. */
    unsigned state=1;
    for(unsigned i=0;i<20000;i++) { fixture();state=state*1664525+1013904223;unsigned at=state%size;blob[at]^=(state>>16)|1;q9_memory_parse(blob,size,&m); }
    puts("Memory discovery: banks, 64-bit addresses, reservations, exclusions, truncation and malformed FDT passed");
}
