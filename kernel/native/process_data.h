/* Portable idata/idref grouping, with native 64-bit pointer fixups. */
#ifndef Q9A_PROCESS_DATA_H
#define Q9A_PROCESS_DATA_H
#include <stdint.h>
#include <stddef.h>
#include "q9k_module.h"
#include "../core/module_bytes.h"
#include "native_cpu.h"

/* Largest static data area of a module: 16 MiB (subject to available loader-supplied RAM). */
#define Q9A_MAX_MODULE_DATA 0x1000000U
struct pd_cursor { uint32_t pos, upper, remaining, last, seen; };
/* -1 malformed, 0 terminator, 1 reference. Lists must be sorted and unique. */
static inline int pd_next(const uint8_t *m,uint32_t end,struct pd_cursor *c,uint32_t *offset)
{
    if (!c->remaining) {
        if (c->pos>end || end-c->pos<4) return -1;
        c->upper=(uint32_t)q9a_read16(m+c->pos)<<16;c->remaining=q9a_read16(m+c->pos+2);c->pos+=4;
        if (!c->remaining) return c->upper?-1:0;
        if (c->remaining>(end-c->pos)/2) return -1;
    }
    *offset=c->upper|q9a_read16(m+c->pos);c->pos+=2;c->remaining--;
    if (c->seen && *offset<=c->last) return -1;
    c->last=*offset;c->seen=1;return 1;
}
static inline int q9a_data_valid(const uint8_t *m,const Q9X_ModuleInfo *info)
{
    uint32_t init=info->idata_offset,refs=info->idref_offset,end=info->size-4;
    uint32_t secondary_bias=q9a_read32(m+0x48);
#if Q9_NATIVE_SECONDARY_BIAS
    if (secondary_bias>info->data_size) return 0;
#else
    if (secondary_bias) return 0;
#endif
    if (info->data_size>Q9A_MAX_MODULE_DATA || info->data_bias>info->data_size ||
        init<88 || init>end || end-init<8 || refs<init+8 || refs>end || (refs&1)) return 0;
    uint32_t start=q9a_read32(m+init),count=q9a_read32(m+init+4);
    if (start>info->data_size || count>info->data_size-start || count!=refs-init-8) return 0;
    struct pd_cursor a={.pos=refs};uint32_t offset;int result;
    for (unsigned int list=0;list<2;list++) {
        a.upper=a.remaining=a.last=a.seen=0;
        while ((result=pd_next(m,end,&a,&offset))>0) {
            if ((offset&7) || offset<start || offset-start>count || count-(offset-start)<8) return 0;
            uint64_t value=q9a_read64(m+init+8+offset-start);
            if (value>(list?info->data_size:init)) return 0;
        }
        if (result<0) return 0;
    }
    for (uint32_t i=a.pos;i<end;i++) if(m[i]) return 0;
    /* Merge the two sorted lists to reject a pointer listed as both code and data. */
    struct pd_cursor first={.pos=refs};
    while (pd_next(m,end,&first,&offset)>0) { }
    struct pd_cursor code={.pos=refs},data={.pos=first.pos};
    uint32_t x=0,y=0;int cx=pd_next(m,end,&code,&x),cy=pd_next(m,end,&data,&y);
    while(cx>0 && cy>0) {
        if(x==y) return 0;
        if(x<y) cx=pd_next(m,end,&code,&x);else cy=pd_next(m,end,&data,&y);
    }
    return 1;
}
static inline int q9a_data_initialize(const uint8_t *m,const Q9X_ModuleInfo *info,uint8_t *data,uint32_t capacity,uint64_t code_base,uint64_t data_base)
{
    if (info->data_size>capacity || !q9a_data_valid(m,info) || (info->data_size && !data) ||
        code_base>UINT64_MAX-info->idata_offset || data_base>UINT64_MAX-info->data_size) return 0;
    for(uint32_t i=0;i<info->data_size;i++) data[i]=0;
    uint32_t init=info->idata_offset,start=q9a_read32(m+init),count=q9a_read32(m+init+4);
    for(uint32_t i=0;i<count;i++) data[start+i]=m[init+8+i];
    struct pd_cursor c={.pos=info->idref_offset};uint32_t offset;
    for(unsigned int list=0;list<2;list++) {
        c.upper=c.remaining=c.last=c.seen=0;
        while(pd_next(m,info->size-4,&c,&offset)>0) {
            uint64_t value=q9a_read64(data+offset)+(list?data_base:code_base);
            for(unsigned int i=0;i<8;i++) data[offset+i]=(uint8_t)(value>>(i*8));
        }
    }
    return 1;
}
#endif
