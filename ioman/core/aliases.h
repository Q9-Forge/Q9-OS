/* System-wide aliases. Both IOMan adapters use the same list and wire format. */
#ifndef Q9_IO_ALIASES_H
#define Q9_IO_ALIASES_H
#include <stddef.h>
#include "../../include/q9alias.h"
#include "../../include/q9errno.h"

static inline char *alias_source(Q9_AliasList *e) { return (char *)(e+1); }
static inline char *alias_target(Q9_AliasList *e) { return alias_source(e)+e->source_size; }
static inline char alias_fold(char c) { return c>='A' && c<='Z' ? c+'a'-'A' : c; }

static inline Q9_AliasList *alias_lookup(Q9_AliasList *list,const char *path)
{
    if(!path || *path!='/') return 0;
    ++path;
    for(;list;list=list->next) {
        const char *s=alias_source(list);
        unsigned i=0;
        while(s[i] && alias_fold(s[i])==alias_fold(path[i])) ++i;
        if(!s[i] && (!path[i] || path[i]=='/')) return list;
    }
    return 0;
}

/* Replace only a leading device component. The output may overlap the input. */
static inline unsigned alias_expand(Q9_AliasList *list,const char *path,char out[256])
{
    unsigned n=0;
    while(path[n]) {
        if(n==255) return Q9_ERR_BPNAM;
        out[n]=path[n]; ++n;
    }
    out[n]=0;
    for(unsigned depth=0;;depth++) {
        Q9_AliasList *e=alias_lookup(list,out);
        if(!e) return 0;
        unsigned from=e->source_size,to=e->target_size-1;
        if(depth==8 || n-from+to>255) return Q9_ERR_BPNAM;
        if(to>from) {
            for(unsigned i=n+1;i>from;--i) out[i-1+to-from]=out[i-1];
        } else {
            for(unsigned i=from;i<=n;++i) out[i-from+to]=out[i];
        }
        n=n-from+to;
        for(unsigned i=0;i<to;++i) out[i]=alias_target(e)[i];
    }
}

static inline unsigned alias_define(Q9_AliasList **list,const char *source,const char *target,
                                    void *(*allocate)(size_t),void (*release)(void *,size_t))
{
    if(!source) return Q9_ERR_BPNAM;
    if(*source=='/') ++source;
    unsigned n=0,t=0;
    while(source[n]) {
        char c=alias_fold(source[n]);
        if(n==31 || ((c<'a'||c>'z') && (!n || c<'0'||c>'9'))) return Q9_ERR_BPNAM;
        ++n;
    }
    if(!n) return Q9_ERR_BPNAM;
    char name[33]={'/'};
    for(unsigned i=0;i<=n;++i) name[i+1]=source[i];
    Q9_AliasList *old=alias_lookup(*list,name);
    if(!target && !old) return Q9_ERR_BPNAM;
    Q9_AliasList *next=old?old->next:0,*prev=old?old->prev:*list;
    if(!old && prev) while(prev->next) prev=prev->next;
    Q9_AliasList *entry=0;
    if(target) {
        if(target[0]!='/' || !target[1] || target[1]=='/') return Q9_ERR_BPNAM;
        while(target[t]) {
            if(t==255 || target[t]<32 || target[t]>126) return Q9_ERR_BPNAM;
            ++t;
        }
        unsigned bytes=sizeof(*entry)+n+t+2;
        entry=allocate(bytes);
        if(!entry) return Q9_ERR_MEMFUL;
        entry->size=bytes;entry->prev=prev;entry->next=next;
        entry->source_count=1;entry->source_size=n+1;entry->target_size=t+1;
        for(unsigned i=0;i<=n;++i) alias_source(entry)[i]=source[i];
        for(unsigned i=0;i<=t;++i) alias_target(entry)[i]=target[i];
    }
    Q9_AliasList **slot=prev?&prev->next:list;
    *slot=entry?entry:next;
    /* Check all affected chains before retiring the old binding. */
    if(entry) {
        for(Q9_AliasList *start=*list;start;start=start->next) {
            Q9_AliasList *e=start;
            unsigned depth=0;
            while(e && depth++<8) e=alias_lookup(*list,alias_target(e));
            if(e) {
                *slot=old;
                release(entry,entry->size);
                return Q9_ERR_BPNAM;
            }
        }
    }
    if(next) next->prev=entry?entry:prev;
    if(old) release(old,old->size);
    return 0;
}

/* Pack complete source-NUL,target-NUL pairs in definition order. */
static inline unsigned alias_read(Q9_AliasList *list,uint8_t *buffer,unsigned capacity)
{
    unsigned used=0;
    for(;list;list=list->next) {
        unsigned size=list->source_size+list->target_size;
        if(size>capacity-used) return capacity;
        for(unsigned i=0;i<size;++i) buffer[used++]=alias_source(list)[i];
    }
    return used;
}
#endif
