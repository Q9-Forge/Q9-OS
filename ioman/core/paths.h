/* IOMan local path tables. Zero denotes a vacant system path. */
#ifndef Q9_IO_PATHS_H
#define Q9_IO_PATHS_H
#include <stdint.h>
struct q9_paths {
    uint32_t *slots, *extra;
    unsigned count, extended;
};

static inline unsigned q9_path_count(struct q9_paths t)
{
    return t.count + (t.extra ? t.extended : 0);
}

static inline uint32_t *q9_path_slot(struct q9_paths t, uint64_t local)
{
    if (local < t.count) return &t.slots[local];
    local -= t.count;
    return t.extra && local < t.extended ? &t.extra[local] : 0;
}

static inline uint32_t q9_system_path(struct q9_paths t, uint64_t local)
{
    uint32_t *slot = q9_path_slot(t, local);
    return slot ? *slot : 0;
}

static inline unsigned q9_free_path(struct q9_paths t)
{
    unsigned local = 0;
    while (local < q9_path_count(t) && q9_system_path(t,local)) ++local;
    return local;
}

/* Dup and fork publish a slot only after the backend accepts the reference.
 * Backend errors use positive OS-9 codes, converted at the ABI boundary. */
static inline int q9_retain_slot(struct q9_paths t, unsigned local, uint32_t id,
                                 void *context, int (*retain)(void *, uint32_t))
{
    uint32_t *slot = q9_path_slot(t,local);
    if (!slot || *slot || !id) return 201;
    int error = retain(context,id);
    if (!error) *slot = id;
    return error;
}

/* Preserve holes and descriptor numbers. A failed reference must never
 * publish a path in the child. The caller supplies a fresh child table. */
static inline void q9_inherit_paths(struct q9_paths child, struct q9_paths parent,
                                    unsigned count, void *context,
                                    int (*retain)(void *, uint32_t))
{
    if (count > q9_path_count(child)) count = q9_path_count(child);
    if (count > q9_path_count(parent)) count = q9_path_count(parent);
    for (unsigned i = 0; i < count; ++i) {
        uint32_t id = q9_system_path(parent,i);
        if (id) (void)q9_retain_slot(child,i,id,context,retain);
    }
}

/* Resolve lexically without consulting init or host state. Multi-dot parent
   components clamp at the selected device root; filename case is preserved. */
static inline int q9_resolve_disk(char out[256], const char *default_device,
                                  const char *base, const char *input)
{
    unsigned int used=0;
    if(!input || !*input) return -215;
    if(input[0]!='/') {
        if(!base || base[0]!='/') return -215;
        while(base[used]) { if(used>=255) return -215; out[used]=base[used]; used++; }
    }
    const char *p=input;
    while(*p) {
        while(*p=='/') p++;
        if(!*p) break;
        const char *part=p; unsigned int size=0,dots=1;
        while(*p && *p!='/') {
            unsigned char c=(unsigned char)*p++;
            if(c<32 || c>126) return -215;
            if(c!='.') dots=0;
            if(++size>255) return -215;
        }
        if(dots) {
            if(!used) return -215;
            for(unsigned int n=1;n<size;n++) {
                unsigned int slash=used;
                while(slash && out[slash-1]!='/') slash--;
                if(slash>1) used=slash-1;
            }
            continue;
        }
        /* Substitute only the first component. Store the physical path so
           relative operations and inherited directories keep the same disk. */
        if(!used && default_device && size==2 &&
           (part[0]=='d'||part[0]=='D') && (part[1]=='d'||part[1]=='D')) {
            if(default_device[0]!='/' || !default_device[1]) return -215;
            part=default_device+1;
            size=0;
            while(part[size]) if(++size>31) return -215;
        }
        if(used+size+1>=256) return -215;
        int device=!used;
        out[used++]='/';
        for(unsigned int i=0;i<size;i++) {
            char c=part[i];
            if(device) {
                if(c>='A'&&c<='Z') c+='a'-'A';
                if((c<'a'||c>'z') && (!i||c<'0'||c>'9')) return -215;
            }
            out[used++]=c;
        }
    }
    if(!used) return -215;
    out[used]=0; return 0;
}

static inline int q9_resolve(char out[256], const char *base, const char *input)
{
    return q9_resolve_disk(out,0,base,input);
}
#endif
