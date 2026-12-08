/* Compatibility loader stage for the existing 68k ROM: D0 and the boot-region
 * list have been preserved by the assembly stub. No allocator is active yet.
 * The ROM already loaded Q9Boot. Normalize its legacy handoff before CInit. */
#include "q9_boot_memory.h"
#include "q9m68k_sysglob.h"
extern void Q9M_CInit(const struct q9_boot_memory *);
static void add(struct q9_boot_memory *m,unsigned long lo,unsigned long hi)
{ if(hi>lo)q9_boot_memory_add(m,0,lo,0,hi-lo,Q9_BOOT_RAM_BYTE|Q9_BOOT_RAM_EXEC,0); }
void Q9M_LoaderStart(void)
{
    struct q9_boot_memory memory;
    unsigned long total=*(volatile unsigned long *)Q9_D_TOTRAM;
    const volatile unsigned long *list=(const volatile unsigned long *)0x1000UL;
    unsigned long first=0x18000UL,top,i,base,size,end;
    q9_boot_memory_init(&memory);
    if(total<0x8000UL)return;
    top=(total-0x8000UL)&~15UL; /* ROM/system stack remains live. */
    for(i=0;i<64;i++) {
        base=list[i*2];size=list[i*2+1];
        if(!base)break;
        if(base>=total)continue; /* ROM modules consume no RAM. */
        if(size>total-base)return;
        end=base+size;if(end>first)first=end;
    }
    if(i==64 || first>0xfffffff0UL)return;
    first=(first+15UL)&~15UL;
    /* The legacy ROM debug/trace area is reserved even in Atomic builds. */
    if(top<=0x144000UL || first>=0x1541c0UL)add(&memory,first,top);
    else {
        if(first<0x144000UL)add(&memory,first,0x144000UL);
        if(top>0x1541c0UL)add(&memory,0x1541c0UL,top);
    }
    if(q9_boot_memory_valid(&memory,0,0xfffffff0UL,16))Q9M_CInit(&memory);
}
