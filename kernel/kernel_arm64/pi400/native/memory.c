/* Firmware FDT memory banks and reservations, per the Devicetree specification. */
#include "memory.h"
#include <string.h>
static int equal(const char *a,const char *b) { while(*a && *a==*b) { a++;b++; } return *a==*b; }
static int prefix(const char *a,const char *b) { while(*b) if(*a++!=*b++) return 0;return 1; }
static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static uint64_t cells(const unsigned char *p,unsigned n) { return n==2?((uint64_t)be32(p)<<32)|be32(p+4):be32(p); }
static int add(struct q9_memory_map *m,uint64_t a,uint64_t size) {
    if(!size) return 1;
    if(size>UINT64_MAX-a || m->count==Q9_MEMORY_RANGES) return 0;
    for(unsigned i=0;i<m->count;i++) if(a<m->range[i].end && a+size>m->range[i].start) return 0;
    m->range[m->count++]=(struct q9_memory_range){a,a+size};return 1;
}
int q9_memory_exclude(struct q9_memory_map *m,uint64_t a,uint64_t size) {
    if(!size) return 1;
    if(size>UINT64_MAX-a) return 0;
    uint64_t b=a+size;
    for(unsigned i=0;i<m->count;i++) {
        struct q9_memory_range r=m->range[i];
        if(a>=r.end || b<=r.start) continue;
        if(a<=r.start && b>=r.end) { m->range[i--]=m->range[--m->count];continue; }
        if(a<=r.start) m->range[i].start=b;
        else if(b>=r.end) m->range[i].end=a;
        else { if(m->count==Q9_MEMORY_RANGES) return 0;
            m->range[i].end=a;m->range[m->count++]=(struct q9_memory_range){b,r.end}; }
    }
    return 1;
}
struct node { unsigned ac,sc,kind,enabled; const unsigned char *reg; unsigned len; };
int q9_memory_parse(const void *blob,size_t available,struct q9_memory_map *out) {
    const unsigned char *p=blob;struct q9_memory_map ram={0},reserved={0};
    struct node stack[32];unsigned depth=0,root_seen=0,done=0;
    *out=(struct q9_memory_map){0};
    if(!p || available<40 || be32(p)!=0xd00dfeed) return 0;
    unsigned total=be32(p+4),so=be32(p+8),st=be32(p+12),ro=be32(p+16);
    unsigned sl=be32(p+36),tl=be32(p+32);
    if(total>available || total<40 || be32(p+20)<17 || be32(p+24)>17 ||
       so<40 || st<40 || ro<40 || (so&3) || (ro&7) || so>total || sl>total-so || st>total || tl>total-st) return 0;
    unsigned end=so+sl;
    while(so+4<=end) {
        unsigned token=be32(p+so);so+=4;
        if(token==1) {
            if(depth==32) return 0;
            unsigned begin=so;while(so<end && p[so]) so++;
            if(so==end) return 0;
            const char *name=(const char *)p+begin;
            unsigned kind=0;
            if(!depth) { if(root_seen++ || *name) return 0; }
            else if(depth==1) {
                if(equal(name,"memory") || prefix(name,"memory@")) kind=1;
                else if(equal(name,"reserved-memory")) kind=2;
            } else if(depth==2 && stack[1].kind==2) kind=3;
            stack[depth++]=(struct node){2,1,kind,1,0,0};so=(so+4)&~3U;
        } else if(token==2) {
            if(!depth) return 0;
            struct node n=stack[--depth];
            if(n.enabled && (n.kind==1 || n.kind==3) && n.reg) {
                unsigned ac=stack[depth-1].ac,sc=stack[depth-1].sc,step=(ac+sc)*4;
                if(ac<1 || ac>2 || sc<1 || sc>2 || n.len%step) return 0;
                for(unsigned j=0;j<n.len;j+=step) {
                    uint64_t a=cells(n.reg+j,ac),size=cells(n.reg+j+ac*4,sc);
                    if(!add(n.kind==1?&ram:&reserved,a,size)) return 0;
                }
            }
        } else if(token==3) {
            if(!depth || end-so<8) return 0;
            unsigned len=be32(p+so),nameoff=be32(p+so+4);so+=8;
            if(len>end-so || nameoff>=tl) return 0;
            unsigned k=nameoff;while(k<tl && p[st+k]) k++;
            if(k==tl) return 0;
            const char *name=(const char *)p+st+nameoff;struct node *n=&stack[depth-1];
            if(equal(name,"#address-cells") || equal(name,"#size-cells")) {
                if(len!=4) return 0;
                if(name[1]=='a') n->ac=be32(p+so);else n->sc=be32(p+so);
            } else if(equal(name,"reg")) { n->reg=p+so;n->len=len; }
            else if(equal(name,"status")) n->enabled=(len==5 && !memcmp(p+so,"okay",5)) || (len==3 && !memcmp(p+so,"ok",3));
            else if(n->kind==2 && equal(name,"ranges") && len) return 0;
            /* Dynamic reserved pools have no backing allocation until an OS creates one. */
            so=(so+len+3)&~3U;
        } else if(token==4) continue;
        else if(token==9) { if(depth || !root_seen) return 0;done=1;break; }
        else return 0;
    }
    if(!done || !ram.count) return 0;
    for(unsigned i=0;i<ram.count;i++) {
        uint64_t size=ram.range[i].end-ram.range[i].start;
        if(size>UINT64_MAX-ram.discovered) return 0;
        ram.discovered+=size;
    }
    for(;;ro+=16) {
        if(ro>total || total-ro<16) return 0;
        uint64_t a=cells(p+ro,2),size=cells(p+ro+8,2);
        if(!a && !size) break;
        if(!q9_memory_exclude(&ram,a,size)) return 0;
    }
    for(unsigned i=0;i<reserved.count;i++) if(!q9_memory_exclude(&ram,reserved.range[i].start,reserved.range[i].end-reserved.range[i].start)) return 0;
    *out=ram;return 1;
}
