/* Q9 native SCF descriptor: OS-9 dd_com/scf_desc field organization, LP64.
 * Extension offsets carry validated initial path/LU options and driver setup.
 * All offsets are module-relative. No embedded host pointers are followed. */
#ifndef Q9A_DESCRIPTOR_H
#define Q9A_DESCRIPTOR_H
#include "io.h"
#include "q9block_manager.h"
#include "../core/module_bytes.h"
enum { Q9_BIND_INPUT,Q9_BIND_OUTPUT,Q9_BIND_MIRROR,Q9_BIND_CONTROL,Q9_BIND_COUNT };
struct q9a_device_binding { char module[32];uint64_t ceiling; };
struct q9a_descriptor {
    char manager[32], driver[32];
    struct q9a_device_config device;
    struct q9a_scf_path_options path;
    struct q9a_scf_lu_options unit;
    uint32_t candidates,count;
    struct q9a_window_defaults window;
    struct q9a_device_binding bindings[Q9_BIND_COUNT];
};
static inline int q9a_desc_range(uint32_t off, uint32_t count, uint32_t end)
{ return off >= 88 && off <= end && count <= end-off; }
static inline int q9a_desc_name(char out[32], const uint8_t *m, uint32_t off, uint32_t start, uint32_t end)
{
    if (off < start || off >= end) return 0;
    for (unsigned int i = 0; i < 32; i++) {
        if (off + i >= end) return 0;
        unsigned char c = m[off+i]; out[i] = (char)c;
        if (!c) return i != 0;
        if ((c < 'a' || c > 'z') && (i == 0 || c < '0' || c > '9')) return 0;
    }
    return 0;
}
static inline int q9a_descriptor_parse(const struct q9a_module_view *v, struct q9a_descriptor *d)
{
    if (!v || v->size > UINT32_MAX || v->size < 92 || v->entry < 88 ||
        !q9a_desc_range(v->entry, 72, v->name) || v->name >= v->size-4) return 0;
    const uint8_t *m = v->image, *c = m + v->entry;
    /* dd_com LP64: port, LU, path-size, type, mode, fm, driver, class, reserved. */
    d->device.timeout_ms = d->device.slots = d->device.stride = 0;
    d->device.port = (uint64_t)q9a_read32(c) | (uint64_t)q9a_read32(c+4)<<32;
    d->device.mode = q9a_read16(c+14);
    if (q9a_read16(c+8) || q9a_read16(c+10) != sizeof(struct q9a_scf_path_options)+272 ||
        q9a_read16(c+12) || !d->device.mode || (d->device.mode & ~3U) ||
        q9a_read16(c+24) != 1 || q9a_read16(c+26) || q9a_read32(c+36) ||
        q9a_read32(c+40) != 1 || q9a_read32(c+44) != 72) return 0;
    uint32_t path = q9a_read32(c+48), unit = q9a_read32(c+52);
    uint32_t fixed_end = v->entry + 72;
    if (path != fixed_end || unit != path + sizeof(d->path) ||
        !q9a_desc_range(unit, sizeof(d->unit), v->name)) return 0;
    uint32_t names = unit + sizeof(d->unit);
    d->candidates=q9a_read32(c+28);
    d->count=q9a_read32(c+32);
    if(d->count>32 || (!d->count != !d->candidates)) return 0;
    uint32_t pos=d->candidates;
    for(unsigned i=0;i<d->count;i++) {
        char name[32];
        if(!q9a_desc_name(name,m,pos,names,v->name)) return 0;
        while(m[pos++]) {}
    }
    if (!q9a_desc_name(d->manager, m, q9a_read32(c+16), names, v->name) ||
        !q9a_desc_name(d->driver, m, q9a_read32(c+20), names, v->name)) return 0;
    d->device.irq = q9a_read32(c+56); d->device.baud = q9a_read32(c+60); d->device.clock = q9a_read32(c+64);
    uint8_t *bytes = (uint8_t *)&d->path;
    for (size_t i = 0; i < sizeof(d->path); i++) bytes[i] = m[path+i];
    bytes = (uint8_t *)&d->unit;
    for (size_t i = 0; i < sizeof(d->unit); i++) bytes[i] = m[unit+i];
    return q9a_scf_options_valid(&d->path, &d->unit);
}
/* PIPEMAN has no hardware driver: kind 2/class 3, one bounded FIFO size. */
struct q9a_pipe_descriptor { char manager[32];uint32_t capacity; };
static inline int q9a_pipe_descriptor_parse(const struct q9a_module_view *v,struct q9a_pipe_descriptor *d)
{
    if(!v || v->size>UINT32_MAX || v->size<92 || !q9a_desc_range(v->entry,72,v->name) || v->name>=v->size-4) return 0;
    const uint8_t *c=v->image+v->entry;
    if(q9a_read64(c) || q9a_read16(c+8) || q9a_read16(c+10) || q9a_read16(c+12)!=2 ||
       q9a_read16(c+14)!=3 || q9a_read32(c+20) || q9a_read16(c+24)!=3 || q9a_read16(c+26) ||
       q9a_read32(c+28) || q9a_read32(c+32) || q9a_read32(c+36) ||
       q9a_read32(c+40)!=1 || q9a_read32(c+44)!=72) return 0;
    for(unsigned i=52;i<72;i+=4) if(q9a_read32(c+i)) return 0;
    d->capacity=q9a_read32(c+48);
    return d->capacity>=64 && d->capacity<=65536 &&
        q9a_desc_name(d->manager,v->image,q9a_read32(c+16),v->entry+72,v->name);
}
/* Driver-specific extension parsing; IOMan only parses the common descriptor. */
static inline int q9a_descriptor_bindings(const struct q9a_module_view *v,struct q9a_descriptor *d)
{
    const uint8_t *m=v->image,*c=m+v->entry;
    uint32_t names=v->entry+72+sizeof(d->path)+sizeof(d->unit);
    uint32_t bindings=q9a_read32(c+68);
    for(unsigned i=0;i<Q9_BIND_COUNT;i++) { d->bindings[i].module[0]=0;d->bindings[i].ceiling=0; }
    d->window=(struct q9a_window_defaults){0};
    if(bindings) {
        if(bindings<names || !q9a_desc_range(bindings,72,v->name) ||
           q9a_read32(m+bindings+4)!=Q9_BIND_COUNT) return 0;
        unsigned version=q9a_read32(m+bindings);
        if(version==2) {
            if(!q9a_desc_range(bindings,84,v->name)) return 0;
            const uint8_t *p=m+bindings+72;
            if(p[5]>15 || p[6]>15 || p[7]>15) return 0;
            if(p[0]==255) {
                if(p[3]<4 || p[4]<3 || p[1]+p[3]>128 || p[2]+p[4]>48) return 0;
            } else if((p[0]!=1 && p[0]!=2) || p[1] || p[2] || p[3]!=40*p[0] || p[4]!=24) return 0;
            d->window=(struct q9a_window_defaults){p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7],
                                                  q9a_read16(p+8),q9a_read16(p+10)};
        } else if(version!=1) return 0;
        for(unsigned i=0;i<Q9_BIND_COUNT;i++) {
            const uint8_t *binding=m+bindings+8+i*16;
            uint32_t name=q9a_read32(binding);
            if(q9a_read32(binding+4)) return 0;
            d->bindings[i].ceiling=q9a_read64(binding+8);
            if(name) {
                if(!q9a_desc_name(d->bindings[i].module,m,name,names,bindings)) return 0;
            } else if(d->bindings[i].ceiling) return 0;
        }
        if((!d->bindings[Q9_BIND_INPUT].module[0] && !d->bindings[Q9_BIND_MIRROR].module[0]) ||
           (!d->bindings[Q9_BIND_OUTPUT].module[0] && !d->bindings[Q9_BIND_MIRROR].module[0])) return 0;
    }
    return 1;
}
struct q9a_remote_descriptor { char manager[32], driver[32], root[33]; struct q9a_device_config device; };
static inline int q9a_remote_descriptor_parse(const struct q9a_module_view *v, struct q9a_remote_descriptor *d)
{
    if (!v || v->size > UINT32_MAX || v->size < 92 || !q9a_desc_range(v->entry,72,v->name) || v->name >= v->size-4) return 0;
    const uint8_t *m=v->image, *c=m+v->entry;
    if (q9a_read16(c+8) || q9a_read16(c+10)!=40 || q9a_read16(c+12)!=0x8000 ||
        (!q9a_read16(c+14) || q9a_read16(c+14)>3) || q9a_read16(c+24)!=2 || q9a_read16(c+26) || q9a_read32(c+28) ||
        q9a_read32(c+32) || q9a_read32(c+36) || q9a_read32(c+40)!=2 || q9a_read32(c+44)!=72 ||
        q9a_read32(c+52)) return 0;
    uint32_t start=v->entry+72;
    if (!q9a_desc_name(d->manager,m,q9a_read32(c+16),start,v->name) ||
        !q9a_desc_name(d->driver,m,q9a_read32(c+20),start,v->name)) return 0;
    uint32_t root=q9a_read32(c+48);
    if (root<start || root>=v->name || m[root]!='/') return 0;
    unsigned int i;
    for (i=0;i<sizeof(d->root)-1;i++) {
        if (root+i>=v->name) return 0;
        unsigned char ch=m[root+i]; d->root[i]=(char)ch;
        if (!ch) break;
        if (i && (ch<'a'||ch>'z') && (ch<'A'||ch>'Z') && (i==1||ch<'0'||ch>'9')) return 0;
    }
    if (i<2 || i==sizeof(d->root)-1) return 0;
    d->device.port=(uint64_t)q9a_read32(c) | (uint64_t)q9a_read32(c+4)<<32;
    d->device.mode=q9a_read16(c+14); d->device.irq=d->device.baud=0;
    d->device.clock=q9a_read32(c+56);
    d->device.timeout_ms=q9a_read32(c+60); d->device.slots=q9a_read32(c+64); d->device.stride=q9a_read32(c+68);
    return d->device.timeout_ms && d->device.timeout_ms<=5000 && d->device.slots && d->device.slots<=32 && d->device.stride;
}

/* Q9 native block descriptor: dd_com port + explicit partition selector. */
struct q9a_block_descriptor { char manager[32],driver[32];uint32_t partition,mode,port; };
static inline int q9a_local_descriptor_parse(const struct q9a_module_view *v,struct q9a_block_descriptor *d,unsigned kind)
{
    if(!v || v->size<92 || v->size>UINT32_MAX || !q9a_desc_range(v->entry,72,v->name) || v->name>=v->size-4) return 0;
    const uint8_t *m=v->image,*c=m+v->entry;
    if(q9a_read32(c+4) || (kind!=1 && q9a_read32(c)) ||
       q9a_read16(c+8) || q9a_read16(c+10)!=40 || q9a_read16(c+12)!=kind ||
       q9a_read16(c+24)!=3 || q9a_read16(c+26) || q9a_read32(c+28) || q9a_read32(c+32) ||
       q9a_read32(c+36) || q9a_read32(c+40)!=3 || q9a_read32(c+44)!=72 ||
       q9a_read32(c+52) || q9a_read32(c+56) || q9a_read32(c+60) || q9a_read32(c+64) || q9a_read32(c+68)) return 0;
    d->mode=q9a_read16(c+14);d->partition=q9a_read32(c+48);d->port=q9a_read32(c);
    return d->mode && d->mode<=3 && (kind==1?((d->partition>=1 && d->partition<=4) || d->partition==Q9_BLOCK_MANAGER_VOLUME):(kind==0x8001 && !d->partition)) &&
        q9a_desc_name(d->manager,m,q9a_read32(c+16),v->entry+72,v->name) &&
        q9a_desc_name(d->driver,m,q9a_read32(c+20),v->entry+72,v->name);
}
static inline int q9a_block_descriptor_parse(const struct q9a_module_view *v,struct q9a_block_descriptor *d)
{ return q9a_local_descriptor_parse(v,d,1); }
#endif
