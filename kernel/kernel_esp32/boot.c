/* Windowed ABI is confined to the ROM loader boundary. The Q9 kernel and all
 * modules are call0. ROM vectors remain active until the final handoff. */
#include <stdint.h>
#include "platform.h"
#define REG(a) (*(volatile uint32_t *)(a))
extern void Cache_Read_Disable_rom(unsigned),Cache_Read_Enable_rom(unsigned),Cache_Flush_rom(unsigned);
extern int cache_flash_mmu_set_rom(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);

/* RBF volume begins at flash 0x10000, already mapped at 0x3f400000.
 * Q9Boot is a contiguous native boot extent in this execution profile. */
static uint32_t be(const volatile uint8_t *p,unsigned n)
{ uint32_t v=0;while(n--)v=(v<<8)|*p++;return v; }
static void failed(void)
{
    while(((REG(0x3ff4001c)>>16)&255)>=126){}
    REG(0x3ff40000)='B'; /* loader failure; kernel has not been entered */
    for(;;){}
}
static const uint8_t *sector(uint32_t lba)
{ if(lba>=8064)failed();return (const uint8_t *)(0x3f400000U+lba*512); }
static uint32_t le32(const volatile uint8_t *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static int crc_valid(const uint8_t *module,uint32_t size)
{
    uint32_t crc=0xffffff;
    for(uint32_t i=0;i<size-3;i++) {
        crc^=(uint32_t)module[i]<<16;
        for(unsigned j=0;j<8;j++)crc=((crc<<1)^((crc&0x800000)?0x800063:0))&0xffffff;
    }
    return ((~crc)&0xffffff)==be(module+size-3,3);
}
static uint32_t q9e_prepare(void)
{
    const uint8_t *id=sector(0);
    uint32_t sectors=be(id,3),root=be(id+8,3),file=0;
    if(sectors!=8064 || be(id+0x68,2)!=512)failed();
    const uint8_t *fd=sector(root);
    uint32_t remaining=be(fd+9,4);
    if(!(fd[0]&128) || remaining>32768 || (remaining&31))failed();
    for(unsigned seg=16;remaining && seg+5<=512;seg+=5) {
        uint32_t first=be(fd+seg,3),count=be(fd+seg+3,2);
        if(!count || first>=sectors || count>sectors-first)failed();
        for(uint32_t n=0;n<count && remaining;n++) {
            const uint8_t *data=sector(first+n);
            for(unsigned at=0;at<512 && remaining;at+=32,remaining-=32) {
                const uint8_t *p=data+at;
                if(p[0]=='Q' && p[1]=='9' && p[2]=='B' && p[3]=='o' && p[4]=='o' && p[5]==('t'|128))
                    file=be(p+29,3);
            }
        }
    }
    if(!file || remaining)failed();
    fd=sector(file);
    uint32_t first=be(fd+16,3),count=be(fd+19,2),size=be(fd+9,4);
    /* Fixed-address Xtensa native profile; reject moved/truncated bootfiles. */
    if(first!=128 || size<96 || size>0x130000 || count<(size+511)/512 ||
       count>sectors-first || be(fd+24,2))failed();
    const uint8_t *kernel=sector(first);
    if(kernel[0]!=0x54 || kernel[1]!=0x58)failed();
    struct q9e_boot_handoff *handoff=(void *)0x3ffdc000U;
    struct q9x_boot_handoff *h=&handoff->common;
    handoff->platform=0;
    q9_boot_memory_init(&h->memory);
    uint32_t kernel_size=le32(kernel+4),entry=le32(kernel+36),data_size=le32(kernel+44);
    if(kernel_size<96 || kernel_size>size || entry<96 || entry>=kernel_size ||
       data_size>0x2c000 || (data_size&15) || le32(kernel+72)!=(uintptr_t)kernel)failed();
    if(!crc_valid(kernel,kernel_size))failed();
    for(uint32_t offset=kernel_size;offset<size;) {
        const uint8_t *module=kernel+offset;
        if(size-offset<96 || module[0]!=0x54 || module[1]!=0x58)failed();
        uint32_t length=le32(module+4),name=le32(module+12);
        if(length<96 || length>size-offset || name<88 || name>=length-3)failed();
        if(length-name>=12 && module[name]=='p' && module[name+1]=='l' &&
           module[name+2]=='a' && module[name+3]=='t' && module[name+4]=='f' &&
           module[name+5]=='o' && module[name+6]=='r' && module[name+7]=='m' && !module[name+8]) {
            if(handoff->platform || !crc_valid(module,length))failed();
            handoff->platform=(uintptr_t)module;
        }
        offset+=length;
    }
    if(!handoff->platform)failed();
    uint32_t heap_start=0x3ffb0000U+data_size;
    q9_boot_memory_add(&h->memory,0,0x3ffae6e0U,0,0x1920,Q9_BOOT_RAM_BYTE,0);
    q9_boot_memory_add(&h->memory,0,heap_start,0,0x3ffdc000U-heap_start,Q9_BOOT_RAM_BYTE,0);
    q9_boot_memory_add(&h->memory,0,0x3ffe0440U,0,0x3ae0,Q9_BOOT_RAM_BYTE,0);
    q9_boot_memory_add(&h->memory,0,0x3ffe4350U,0,0x1bcb0,Q9_BOOT_RAM_BYTE,0);
    uint32_t iram_end=le32(kernel+64);
    if(iram_end<0x40084000U || iram_end>=0x400a0000U || (iram_end&15))failed();
    q9_boot_memory_add(&h->memory,0,iram_end,0,0x400a0000U-iram_end,Q9_BOOT_RAM_EXEC,0);
    if(!q9_boot_memory_valid(&h->memory,0,0x400a0000U,16))failed();
    h->range_count=1;h->ranges[0].base=(uintptr_t)kernel;h->ranges[0].size=size;
    return (uintptr_t)kernel+0xcd0000U+entry;
}
void q9e_boot(void)
{
    REG(0x3ff0002c)|=1;REG(0x3ff00030)&=~1U;
    REG(0x3ff480a4)=0x50d83aa1;REG(0x3ff4808c)=0;REG(0x3ff480a4)=0;
    for(unsigned base=0x3ff5f000;base<=0x3ff60000;base+=0x1000){REG(base+0x64)=0x50d83aa1;REG(base+0x48)=0;REG(base+0x64)=0;}
    Cache_Read_Disable_rom(0);Cache_Flush_rom(0);
    int error=cache_flash_mmu_set_rom(0,0,0x400d0000,0x10000,64,63);
    error|=cache_flash_mmu_set_rom(0,0,0x3f400000,0x10000,64,63);
    if(error) for(;;) {}
    REG(0x3ff00044)&=~0x15U; /* unmask IROM0, IRAM0 and DROM0 */
    Cache_Read_Enable_rom(0);
    uint32_t entry=q9e_prepare();
    ((void (*)(void))(uintptr_t)entry)();
    failed();
}
