/* Minimal virt identity map for coherent RAM on hardware/KVM.
 * This enables normal cacheable RAM and device MMIO, not process isolation. */
#include <stdint.h>
#include "../../native/boot_environment.h"
#include "platform.h"
#ifdef Q9A_IDENTITY_MMU
#define TABLE_ENTRIES 512U
#define PAGE_SIZE UINT64_C(4096)
#define BLOCK_SIZE ((uint64_t)Q9A_IDENTITY_BLOCK_SIZE)
#define RAM_TABLES 3U /* level-2 tables for VA 1..4 GiB (T0SZ=32) */
#define VALID_BLOCK UINT64_C(1)
#define VALID_TABLE UINT64_C(3) /* also a level-3 page descriptor */
#define DEVICE_BLOCK (VALID_BLOCK|(UINT64_C(1)<<10)|(UINT64_C(1)<<53)|(UINT64_C(1)<<54))
#define NORMAL_MEMORY ((UINT64_C(1)<<2)|(UINT64_C(3)<<8)|(UINT64_C(1)<<10))
#define EL0_ACCESS (UINT64_C(1)<<6)
#define READ_ONLY (UINT64_C(1)<<7)
static uint64_t level1[TABLE_ENTRIES] __attribute__((aligned(4096)));
static uint64_t level2[RAM_TABLES][TABLE_ENTRIES] __attribute__((aligned(4096)));
static uint64_t pool_pages[TABLE_ENTRIES] __attribute__((aligned(4096)));

static int usable_block(const struct q9a_boot_environment *env,uint64_t address)
{
    for(uint64_t i=0;i<q9a_memory_count(env);i++)
        if(address>=q9a_memory_start(env,i) && address+BLOCK_SIZE<=q9a_memory_end(env,i)) return 1;
    return 0;
}
#endif
void q9a_enable_identity_mmu(const struct q9a_boot_environment *env)
{
#ifdef Q9A_IDENTITY_MMU
    /* VA 0..1 GiB: privileged device MMIO, execute-never. */
    level1[0]=DEVICE_BLOCK;
    for(unsigned i=0;i<RAM_TABLES;i++) level1[1+i]=(uintptr_t)level2[i]|VALID_TABLE;
    /* The reserved first 16 MiB is privileged except for the boot module pool.
     * Boot module code is readable and executable at EL0/EL1, never writable
     * (ARM implies PXN for EL0-writable memory). Usable RAM ranges from the
     * boot environment are EL0 writable; addresses outside them stay unmapped. */
    uint64_t pool_block=Q9A_BOOT_POOL_ADDRESS&~(BLOCK_SIZE-1);
    for(unsigned i=0;i<TABLE_ENTRIES;i++) {
        uint64_t page=pool_block+(uint64_t)i*PAGE_SIZE;
        pool_pages[i]=page|VALID_TABLE|NORMAL_MEMORY;
        if(page>=Q9A_BOOT_POOL_ADDRESS && page<Q9A_KERNEL_ADDRESS) pool_pages[i]|=EL0_ACCESS|READ_ONLY;
    }
    for(uint64_t address=Q9A_RAM_BASE;address<(uint64_t)Q9A_USABLE_LIMIT;address+=BLOCK_SIZE) {
        uint64_t index=(address-Q9A_RAM_BASE)/BLOCK_SIZE,*entry=&level2[index/TABLE_ENTRIES][index%TABLE_ENTRIES];
        if(address==pool_block) *entry=(uintptr_t)pool_pages|VALID_TABLE;
        else if(address<Q9A_RESERVED_END) *entry=address|VALID_BLOCK|NORMAL_MEMORY;
        else if(usable_block(env,address)) *entry=address|VALID_BLOCK|NORMAL_MEMORY|EL0_ACCESS;
        else *entry=0;
    }
    uint64_t mair=0xff00; /* index 0 Device-nGnRnE, index 1 Normal WBWA */
    uint64_t tcr=32U|(1U<<8)|(1U<<10)|(3U<<12)|(1U<<23)|(UINT64_C(2)<<32);
    uint64_t root=(uintptr_t)level1,control;
    __asm__ volatile("dsb sy; msr mair_el1, %0; msr tcr_el1, %1; msr ttbr0_el1, %2; isb; tlbi vmalle1; dsb sy; isb"
                     : : "r"(mair),"r"(tcr),"r"(root) : "memory");
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(control));
    control|=1U|(1U<<2)|(1U<<12);
    __asm__ volatile("msr sctlr_el1, %0; isb" : : "r"(control) : "memory");
#else
    (void)env;
#endif
}
