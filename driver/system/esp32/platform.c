/* Original ESP32 board support, packaged as the Q9 system module "platform". */
#include "platform.h"
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
struct state { uint32_t tick_cycles; uint32_t erase_block[1024]; };
extern int Q9E_FlashRom(uint32_t,const uint32_t *);
extern const uint32_t __platform_iram_load[],__platform_iram_start[],__platform_iram_end[];
static void put(unsigned char c)
{
    while(((REG(0x3ff4001c)>>16)&255)>=126){}
    REG(0x3ff40000)=c;
}
static void timer_init(void *context,uint32_t hz)
{ ((struct state *)context)->tick_cycles=REG(0x3ffe01e0)*1000000U/hz; }
static void timer_ack(void *context)
{
    uint32_t now;__asm__ volatile("rsr %0, ccount":"=a"(now));
    now+=((struct state *)context)->tick_cycles;
    __asm__ volatile("wsr %0, ccompare0"::"a"(now));
}
static void timer_enable(void *context)
{ timer_ack(context);uint32_t v=64;__asm__ volatile("wsr %0, intenable; rsync"::"a"(v)); }
static void idle(void) { __asm__ volatile("waiti 0" ::: "memory"); }
static void halt(void) { for(;;)__asm__ volatile("waiti 15" ::: "memory"); }
static void reset(void)
{
    /* Drain UART0 before asserting RTC_CNTL_SW_SYS_RST. */
    while((REG(0x3ff4001c)>>16)&255){}
    REG(0x3ff48000) |= 1U<<31;
    halt();
}
static uint32_t write_sector(void *context,uint32_t lba,const uint8_t *data)
{
    if(lba>=Q9E_SECTORS || !data || !context)return 0xe1;
    /* Neither a stale path nor a second update may erase executing code. */
    if(lba-Q9E_HANDOFF->boot_lsn<Q9E_BANK_SIZE/512U)return 0xd6;
    struct state *state=context;
    uint32_t address=Q9E_VOLUME_OFFSET+(lba/8)*4096;
    const uint8_t *mapped=(const void *)(uintptr_t)(Q9E_VOLUME_BASE+address-Q9E_VOLUME_OFFSET);
    uint8_t *copy=(void *)state->erase_block;
    uint32_t ps;__asm__ volatile("rsil %0, 15":"=a"(ps)::"memory");
    unsigned offset=(lba%8)*512;int changed=0;
    for(unsigned i=0;i<4096;i++)copy[i]=mapped[i];
    for(unsigned i=0;i<512;i++){if(copy[offset+i]!=data[i])changed=1;copy[offset+i]=data[i];}
    int error=changed?Q9E_FlashRom(address,state->erase_block):0;
    if(!error)for(unsigned i=0;i<4096;i++)if(mapped[i]!=copy[i]){error=1;break;}
    __asm__ volatile("wsr %0, ps; rsync"::"a"(ps):"memory");
    return error?0xf5U:0;
}
uint32_t mod_entry(struct q9e_platform_ops *ops)
{
    /* The ROM loader has handed off; its IRAM region can hold flash routines. */
    volatile uint32_t *to=(void *)__platform_iram_start;
    const uint32_t *from=__platform_iram_load;
    while(to<__platform_iram_end)*to++=*from++;
    __asm__ volatile("memw; isync" ::: "memory");
    ops->abi=Q9E_PLATFORM_ABI;ops->size=sizeof(*ops);ops->context=0;
    ops->put=put;ops->timer_init=timer_init;ops->timer_ack=timer_ack;
    ops->timer_enable=timer_enable;ops->idle=idle;ops->halt=halt;ops->reset=reset;ops->write_sector=write_sector;
    return 0;
}
