#include <stdint.h>
#include "../../kernel_common/q9k_boot.h"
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
static uint32_t crc24_update(const uint8_t *p,uint32_t n,uint32_t crc)
{uint32_t i;for(i=0;i<n;i++){unsigned int bit;crc^=(uint32_t)p[i]<<16;for(bit=0;bit<8;bit++)crc=((crc<<1)^((crc&0x800000U)?0x800063U:0U))&0xffffffU;}return crc;}
static uint32_t seal_check(const uint8_t *p,uint32_t remain,uint32_t *size,uint32_t *entry){
 uint32_t n,i,name;uint16_t x=0;if(remain<0x58||p[0]!=0xfc||p[1]!=0x4a)return 0;
 n=(uint32_t)p[4]|((uint32_t)p[5]<<8)|((uint32_t)p[6]<<16)|((uint32_t)p[7]<<24);
 if(n<0x5c||n>remain)return 0;for(i=0;i<0x58;i+=2)x^=(uint16_t)p[i]|((uint16_t)p[i+1]<<8);if(x!=0xffff)return 0;
 name=(uint32_t)p[0x0c]|((uint32_t)p[0x0d]<<8)|((uint32_t)p[0x0e]<<16)|((uint32_t)p[0x0f]<<24);
 if(name<0x58||name>=n)return 0;for(i=name;i<n&&p[i];++i){}if(i==n)return 0;
 *entry=(uint32_t)p[0x24]|((uint32_t)p[0x25]<<8)|((uint32_t)p[0x26]<<16)|((uint32_t)p[0x27]<<24);
 if((*entry&&(*entry<0x58||*entry>=n))||(!p[0x12]&&!p[0x13])||
    p[n-4]!=0||crc24_update(p,n,0xffffffU)!=0x800fe3U)
  return 0;
 *size=n;
 return 1;
}
static int load_ranges(const uint8_t *p, uint32_t end, uint32_t *size, uint32_t *start)
{
 uint32_t ks,entry,off;
 if(!seal_check(p,end,&ks,&entry)||p[0x12]!=1||p[0x13]!=0x0c||p[0x58]!='k'||p[0x59]!='e'||p[0x5a]!='r'||p[0x5b]!='n'||p[0x5c]!='e'||p[0x5d]!='l'||Q9X_KERNEL_RAM_SIZE<ks||Q9X_KERNEL_RAM_SIZE>HI-LO-12U)return 0;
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
extern unsigned sata_boot_read(void *, unsigned);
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
        if (candidate[18] != usb[18] || candidate[19] != usb[19]) return 0;
        const uint8_t *a = candidate + *(const uint32_t *)(candidate + 12);
        const uint8_t *b = usb + *(const uint32_t *)(usb + 12);
        while (*a && *a == *b) { ++a; ++b; }
        if (*a != *b) return 0;
        usb += n;
        left -= n;
    }
    return !left;
}

static void choose_stream(const MbInfo *mi, const uint8_t **stream, uint32_t *size)
{
    /* Keep USB intact until the entire candidate passes validation. */
    unsigned base = ((uintptr_t)*stream + *size + PAGE - 1) & ~(PAGE - 1);
    unsigned limit = 1024 * 1024;
    for (unsigned pos = 0; pos < mi->mmap_len;) {
        const MbMap *m = (const MbMap *)(mi->mmap_addr + pos);
        if (mi->mmap_len - pos < sizeof(*m) || m->size < 20 ||
            m->size > mi->mmap_len - pos - 4) break;
        pos += m->size + 4;
        if (m->type != 1 || m->base > base || m->base + m->length < base + limit) continue;
        const uint8_t *candidate = (const uint8_t *)base;
        unsigned n = sata_boot_read((void *)base, limit), ks, entry;
        if (n && load_ranges(candidate, n, &ks, &entry) && compatible(*stream, *size, candidate)) {
            *stream = candidate;
            *size = n;
            boot_report("Q9Boot: SATA /q9/q9boot\r\n");
            return;
        }
        if (n) boot_report("Q9Boot: invalid SATA stream\r\n");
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
