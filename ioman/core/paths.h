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

static inline char q9_device_fold(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
}

static inline int q9_device_char(char lower, unsigned index)
{
    return (lower >= 'a' && lower <= 'z') || (index && lower >= '0' && lower <= '9');
}

/* Return the suffix only when the complete device component matches. */
static inline const char *q9_device_suffix(const char *device, const char *path)
{
    if (!path || *device != '/' || !device[1]) return 0;
    while (*device && *device == *path) { ++device; ++path; }
    return !*device && (!*path || *path == '/') ? path : 0;
}

/* Descriptor lookups compare a length-delimited name to a module name. */
static inline int q9_device_name_equal(const char *name, unsigned size, const char *module)
{
    for (unsigned i = 0; i < size; ++i)
        if (!module[i] || q9_device_fold(name[i]) != q9_device_fold(module[i])) return 0;
    return !module[size];
}

/* Extract the leading device component, including its slash. The suffix of a raw device name
 * ("/<device>@" alone) is not part of it. */
static inline unsigned q9_device_component(const char *path, char *out, unsigned capacity)
{
    if (!path || *path != '/' || capacity < 3) return 0;
    out[0] = '/';
    unsigned size = 1;
    while (path[size] && path[size] != '/') {
        if (path[size] == '@' && size > 1 && !path[size + 1]) break;
        char c = q9_device_fold(path[size]);
        if (size == capacity - 1 || !q9_device_char(c, size - 1)) return 0;
        out[size++] = c;
    }
    out[size] = 0;
    return size > 1 ? size : 0;
}

/* Resolve lexically without consulting init or host state. Multi-dot parent
   components clamp at the selected device root; filename case is preserved. */
static inline int q9_resolve(char out[256], const char *base, const char *input)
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
        if(used+size+1>=256) return -215;
        int device=!used;
        out[used++]='/';
        for(unsigned int i=0;i<size;i++) {
            char c=part[i];
            if(device) {
                c = q9_device_fold(c);
                /* "/<device>@" alone names the raw device. */
                int raw = c == '@' && i && i == size - 1 && !*p;
                if (!raw && !q9_device_char(c, i)) return -215;
            }
            out[used++]=c;
        }
    }
    if(!used) return -215;
    out[used]=0; return 0;
}
#endif
