#include <stdint.h>
#include "../../../paramblock/q9k_boot.h"
#define MB_SIG 0x2BADB002U
#define MB_MMAP 0x40U
#define MB_MODS 8U
#define MB_CMDLINE 4U
#define LO 0x100000U
#define HI 0xFFFFF000U
#define PAGE 4096U
#ifndef Q9X_KERNEL_RAM_SIZE
#error Q9X_KERNEL_RAM_SIZE must match the linked kernel memory span
#endif
typedef struct { uint32_t flags,low,high,dev,cmdline,mods_count,mods_addr,syms[4],mmap_len,mmap_addr; } MbInfo;
typedef struct { uint32_t start,end,string,reserved; } MbMod;
typedef struct __attribute__((packed)) { uint32_t size; uint64_t base,length; uint32_t type; } MbMap;
static struct q9x_boot_handoff handoff;
static void bytes_copy(uint8_t *d,const uint8_t*s,uint32_t n){while(n--)*d++=*s++;}
static uint32_t string_size(const char *s){uint32_t n=0;if(!s)return 0;do{++n;}while(*s++);return n;}
#include "../../../../include/q9boot_slots.h"
#include "../../../../include/q9boot_devices.h"
static int seal_check(const uint8_t *p, uint32_t remain, uint32_t *size, uint32_t *entry)
{
    *size = q9_boot_module(p, remain, 0x4afc);
    if (!*size) return 0;
    *entry = q9a_read32(p + 36);
    return 1;
}
static int load_ranges(const uint8_t *p, uint32_t end, uint32_t *size, uint32_t *start)
{
 uint32_t ks,entry,off;
 if(!seal_check(p,end,&ks,&entry)||!q9_boot_kernel(p)||Q9X_KERNEL_RAM_SIZE<ks||Q9X_KERNEL_RAM_SIZE>HI-LO-12U)return 0;
 if((uint32_t)(uintptr_t)p<LO+12U+ks && LO+12U<(uint32_t)(uintptr_t)p+end)return 0;
 q9_boot_memory_init(&handoff.memory);handoff.range_count=0;
 handoff.ranges[handoff.range_count].base=LO+12;handoff.ranges[handoff.range_count++].size=ks;
 /* Place the fixed-address kernel module at its linked VMA (header begins at 1 MiB). */
 off=ks;
 while(off<end){uint32_t n,e;if(handoff.range_count>=Q9X_LOADER_RANGES||!seal_check(p+off,end-off,&n,&e))return 0;
   handoff.ranges[handoff.range_count].base=(uint32_t)(uintptr_t)(p+off);handoff.ranges[handoff.range_count++].size=n;off+=n;}
 if(off!=end)return 0;
 *size=ks;
 *start=entry;
 return entry != 0;
}

#ifdef Q9_SATA_BOOT
extern unsigned sata_boot_read(void *, unsigned, int (*)(const uint8_t *,unsigned,void *), void *, int *);
extern void boot_report(const char *);

/* A truncated stream can end exactly at a valid module boundary. Check
 * the complete boot set, permitting new editions and sizes on disk. */
static int compatible(const uint8_t *usb, unsigned left, const uint8_t *kernel)
{
    for (unsigned i = 0; i < handoff.range_count; ++i) {
        unsigned n, e;
        if (!seal_check(usb, left, &n, &e)) return 0;
        const uint8_t *candidate = i ? (const uint8_t *)handoff.ranges[i].base :
            kernel;
        if (!q9_boot_same_module(candidate, usb)) return 0;
        usb += n;
        left -= n;
    }
    return !left;
}

struct recovery_stream { const uint8_t *data; unsigned size; };

static int accept_sata(const uint8_t *candidate, unsigned n, void *ctx)
{
    const struct recovery_stream *usb = ctx;
    unsigned ks, entry;
    if (load_ranges(candidate, n, &ks, &entry) && compatible(usb->data, usb->size, candidate))
        return 1;
    boot_report("Q9Boot: invalid SATA stream\r\n");
    return 0;
}

static void choose_stream(const MbInfo *mi, const uint8_t **stream, uint32_t *size)
{
    /* Keep USB intact until the entire candidate passes validation. */
    unsigned base = ((uintptr_t)*stream + *size + PAGE - 1) & ~(PAGE - 1);
    unsigned limit = Q9_BOOT_LIMIT;
    for (unsigned pos = 0; pos < mi->mmap_len;) {
        const MbMap *m = (const MbMap *)(mi->mmap_addr + pos);
        if (mi->mmap_len - pos < sizeof(*m) || m->size < 20 ||
            m->size > mi->mmap_len - pos - 4) break;
        pos += m->size + 4;
        if (m->type != 1 || m->base > base || m->base + m->length < base + limit) continue;
        const uint8_t *candidate = (const uint8_t *)base;
        struct recovery_stream usb = {*stream, *size};
        int backup = 0;
        unsigned n = sata_boot_read((void *)base, limit, accept_sata, &usb, &backup);
        if (n) {
            *stream = candidate;
            *size = n;
            boot_report(backup ? "Q9Boot: SATA " Q9_SATA_VOLUME "/" Q9_BOOT_BACKUP "\r\n" : "Q9Boot: SATA " Q9_SATA_VOLUME "/" Q9_BOOT_PRIMARY "\r\n");
            return;
        }
        break;
    }
    boot_report("Q9Boot: USB recovery stream\r\n");
}
#endif

static int add_ram(uint32_t a,uint32_t b){a=(a+15)&~15U;b&=~15U;return b<=a||q9_boot_memory_add(&handoff.memory,0,a,0,b-a,Q9_BOOT_RAM_BYTE,0);}
void q9boot_main(uint32_t sig,uint32_t addr){
 const MbInfo *mi=(const MbInfo *)(uintptr_t)addr;const MbMod *mods;const uint8_t *p;uint32_t end,ks,entry,off=0,reserved=LO;
 if(sig!=MB_SIG||!mi||!(mi->flags&MB_MODS)||mi->mods_count!=1||!(mi->flags&MB_MMAP))goto bad;
 mods=(const MbMod *)(uintptr_t)mi->mods_addr;if(mods[0].end<=mods[0].start)goto bad;p=(const uint8_t *)(uintptr_t)mods[0].start;end=mods[0].end-mods[0].start;
#ifdef Q9_SATA_BOOT
 choose_stream(mi, &p, &end);
#endif
 if(!load_ranges(p,end,&ks,&entry))goto bad;
 /* Reserve loader/kernel and every Multiboot structure and source buffer. */
 if(LO+12U+Q9X_KERNEL_RAM_SIZE>reserved)reserved=LO+12U+Q9X_KERNEL_RAM_SIZE;
 #define R(a,n) do{uint32_t _a=(a),_n=(n);if(_a+_n<_a)goto bad;if(_a+_n>reserved)reserved=_a+_n;}while(0)
 R(addr,sizeof(*mi));R(mi->mods_addr,sizeof(MbMod));R((uint32_t)(uintptr_t)p,end);R(mi->mmap_addr,mi->mmap_len);
 if((mi->flags&MB_CMDLINE)&&mi->cmdline)R(mi->cmdline,string_size((const char *)(uintptr_t)mi->cmdline));
 if(mods[0].string)R(mods[0].string,string_size((const char *)(uintptr_t)mods[0].string));
 if(reserved>HI)goto bad;
 reserved=(reserved+PAGE-1)&~(PAGE-1);
 for(off=0;off<mi->mmap_len;){const MbMap *m;uint64_t e;uint32_t a,b;
  if(mi->mmap_len-off<sizeof(MbMap))goto bad;m=(const MbMap *)(uintptr_t)(mi->mmap_addr+off);e=m->base+m->length;
  if(m->size<20||m->size>mi->mmap_len-off-4||e<m->base)goto bad;off+=m->size+4;if(m->type!=1||m->base>=HI)continue;
  if(e>HI)e=HI;a=m->base<LO?LO:(uint32_t)m->base;b=(uint32_t)e;if(a<reserved)a=reserved;if(b>a&&!add_ram(a,b))goto bad;
 }
 if(!q9_boot_memory_valid(&handoff.memory,0,HI,16))goto bad;
 bytes_copy((uint8_t *)(uintptr_t)(LO+12),p,ks);
 ((void (*)(struct q9x_boot_handoff *))(uintptr_t)(LO+12+entry))(&handoff);
 bad: for(;;)__asm__ volatile("cli; hlt");
}
