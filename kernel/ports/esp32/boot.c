/* Windowed ABI is confined to the ROM loader boundary. The Q9 kernel and all
 * modules are call0. ROM vectors remain active until the final handoff. */
#include <stdint.h>
#include "platform.h"
#include "../../core/module_format.h"
#ifdef Q9E_RADIO
#include "../../../driver/network/esp32/shared.h"
#define BOOT_CPU 1
#define DATA_BASE 0x3ffcd000U
#else
#define BOOT_CPU 0
#define DATA_BASE 0x3ffb0000U
#endif
#define REG(a) (*(volatile uint32_t *)(a))
extern void Cache_Read_Disable_rom(unsigned),Cache_Read_Enable_rom(unsigned),Cache_Flush_rom(unsigned);
extern int cache_flash_mmu_set_rom(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);

#include "boot_image.h"
#define be q9e_be
static void failed(void)
{
    while(((REG(0x3ff4001c)>>16)&255)>=126){}
    REG(0x3ff40000)='B'; /* loader failure; kernel has not been entered */
    for(;;){}
}
static const uint8_t *sector(uint32_t lba)
{ if(lba>=Q9E_SECTORS)failed();return (const uint8_t *)(Q9E_VOLUME_BASE+lba*512); }
static unsigned boot_name(const uint8_t *p)
{
    if((p[0]|32)!='q'||p[1]!='9'||(p[2]|32)!='b'||(p[3]|32)!='o'||(p[4]|32)!='o')return 0;
    if((p[5]|32)==('t'|128))return 1;
    return (p[5]|32)=='t' && p[6]=='.' && (p[7]|32)=='o' && (p[8]|32)=='l' &&
           (p[9]|32)==('d'|128) ? 2 : 0;
}

static void put(unsigned c)
{
    while(((REG(0x3ff4001c)>>16)&255)>=126){}
    REG(0x3ff40000)=c;
}

static uint32_t q9e_prepare(void)
{
    const uint8_t *id=sector(0);
    uint32_t sectors=be(id,3),root=be(id+8,3),file=0,old=0;
    if(sectors!=Q9E_SECTORS || be(id+0x68,2)!=512)failed();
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
                unsigned which=boot_name(p);
                if(which==1)file=be(p+29,3);
                if(which==2)old=be(p+29,3);
            }
        }
    }
    if(remaining)failed();
    uint32_t first=0,size=0,platform=0;
    for(unsigned backup=0;backup<2;backup++) {
        unsigned lsn=backup?old:file;
        if(!lsn || lsn>=sectors)continue;
        fd=sector(lsn);
        first=q9e_extent(fd);
        if(!first)continue;
        size=be(fd+9,4);
        platform=q9e_validate_boot(sector(first),size);
        if(platform) {
            put('Q');put('9');put(':');put(backup?'B':'P');put(' ');
            for(int shift=12;shift>=0;shift-=4) {
                unsigned x=(first>>shift)&15;
                put(x<10?'0'+x:'A'+x-10);
            }
            put('\r');put('\n');
            break;
        }
    }
    if(!platform)failed();
    /* RBF keeps its linear view. Alias the selected physical pages into
     * both the linked instruction and constant address ranges. */
    unsigned physical=Q9E_VOLUME_OFFSET+first*512;
    Cache_Read_Disable_rom(BOOT_CPU);Cache_Flush_rom(BOOT_CPU);
    int error=cache_flash_mmu_set_rom(BOOT_CPU,0,0x400e0000,physical,64,Q9E_BANK_SIZE>>16);
    error|=cache_flash_mmu_set_rom(BOOT_CPU,0,Q9E_BOOT_BASE,physical,64,Q9E_BANK_SIZE>>16);
    Cache_Read_Enable_rom(BOOT_CPU);
    if(error)failed();
    const uint8_t *kernel=(const void *)Q9E_BOOT_BASE;
    struct q9e_boot_handoff *handoff=Q9E_HANDOFF;
    struct q9x_boot_handoff *h=&handoff->common;
    handoff->platform=Q9E_BOOT_BASE+platform;
    handoff->boot_lsn=first;
    q9_boot_memory_init(&h->memory);
    uint32_t entry=q9a_read32(kernel+36),data_size=q9a_read32(kernel+44);
    uint32_t heap_start=DATA_BASE+data_size;
    if(heap_start>=0x3ffdc000U)failed();
#ifndef Q9E_RADIO
    q9_boot_memory_add(&h->memory,0,0x3ffae6e0U,0,0x1920,Q9_BOOT_RAM_BYTE,0);
#endif
    q9_boot_memory_add(&h->memory,0,heap_start,0,0x3ffdc000U-heap_start,Q9_BOOT_RAM_BYTE,0);
    q9_boot_memory_add(&h->memory,0,0x3ffe0440U,0,0x3ae0,Q9_BOOT_RAM_BYTE,0);
    q9_boot_memory_add(&h->memory,0,0x3ffe4350U,0,0x1bcb0,Q9_BOOT_RAM_BYTE,0);
    uint32_t iram_end=q9a_read32(kernel+64);
    if(iram_end<0x40084000U || iram_end>=0x400a0000U || (iram_end&15))failed();
    q9_boot_memory_add(&h->memory,0,iram_end,0,0x400a0000U-iram_end,Q9_BOOT_RAM_EXEC,0);
    if(!q9_boot_memory_valid(&h->memory,0,0x400a0000U,16))failed();
    h->range_count=1;h->ranges[0].base=(uintptr_t)kernel;h->ranges[0].size=size;
    return (uintptr_t)kernel+0xcd0000U+entry;
}
void q9e_boot(void)
{
#ifndef Q9E_RADIO
    REG(0x3ff0002c)|=1;REG(0x3ff00030)&=~1U;
    REG(0x3ff480a4)=0x50d83aa1;REG(0x3ff4808c)=0;REG(0x3ff480a4)=0;
    for(unsigned base=0x3ff5f000;base<=0x3ff60000;base+=0x1000){REG(base+0x64)=0x50d83aa1;REG(base+0x48)=0;REG(base+0x64)=0;}
#endif
    Cache_Read_Disable_rom(BOOT_CPU);Cache_Flush_rom(BOOT_CPU);
    int error=cache_flash_mmu_set_rom(BOOT_CPU,0,Q9E_VOLUME_BASE,Q9E_VOLUME_OFFSET,64,Q9E_SECTORS/128);
    if(error) for(;;) {}
    REG(BOOT_CPU ? 0x3ff0005c : 0x3ff00044)&=~0x15U; /* unmask IROM0, IRAM0 and DROM0 */
    Cache_Read_Enable_rom(BOOT_CPU);
    uint32_t entry=q9e_prepare();
#ifdef Q9E_RADIO
    Q9_RADIO->active_bank=Q9E_VOLUME_OFFSET+Q9E_HANDOFF->boot_lsn*512;
    sta_store(&Q9_RADIO->booted,1);
#endif
    ((void (*)(void))(uintptr_t)entry)();
    failed();
}
