/* Minimal virt identity map for coherent RAM on hardware/KVM.
 * This enables normal cacheable RAM and device MMIO, not process isolation. */
#include <stdint.h>
#ifdef Q9A_IDENTITY_MMU
static uint64_t level1[512] __attribute__((aligned(4096)));
static uint64_t level2[512] __attribute__((aligned(4096)));
static uint64_t boot_pages[512] __attribute__((aligned(4096)));
static uint64_t kernel_pages[512] __attribute__((aligned(4096)));
#endif
void q9a_enable_identity_mmu(void *heap, __SIZE_TYPE__ size)
{
#ifdef Q9A_IDENTITY_MMU
    /* VA 0..1 GiB: privileged device MMIO, execute-never. */
    level1[0]=UINT64_C(1)|(UINT64_C(1)<<10)|(UINT64_C(1)<<53)|(UINT64_C(1)<<54);
    level1[1]=(uintptr_t)level2|3;
    /* virt RAM: 128 MiB at 0x40000000. Boot module code is user-readable
       and executable at EL0/EL1, but never user-writable (implicit ARM PXN). */
    for (unsigned int i=0;i<64;i++)
        level2[i]=(UINT64_C(0x40000000)+(uint64_t)i*0x200000)|1|(1U<<2)|(3U<<8)|(1U<<10);
    for(unsigned i=8;i<64;i++) level2[i]|=1U<<6;
    level2[0]=(uintptr_t)boot_pages|3;
    for(unsigned i=0;i<512;i++) {
        uintptr_t page=UINT64_C(0x40000000)+(uintptr_t)i*4096;
        boot_pages[i]=page|3|(1U<<2)|(3U<<8)|(1U<<10);
        if(page>=0x40100000) boot_pages[i]|=3U<<6;
    }
    level2[1]=(uintptr_t)kernel_pages|3;
    for (unsigned int i=0;i<512;i++) {
        uintptr_t page=UINT64_C(0x40200000)+(uintptr_t)i*4096;
        kernel_pages[i]=page|1|2|(1U<<2)|(3U<<8)|(1U<<10);
        if (page>=(uintptr_t)heap && page<(uintptr_t)heap+size) kernel_pages[i]|=1U<<6;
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
    (void)heap; (void)size;
#endif
}
