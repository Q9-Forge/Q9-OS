/* Probe the actual Pi loader tables using architectural translation requests. */
#include "../../pi400/native/identity_mmu.c"
static struct q9a_boot_environment env;
static struct q9_memory_map map;
int q9_pi_gpu_range(uint32_t *base,uint32_t *size)
{
    *base=0x3c000000; *size=0x04000000;
    return 1;
}
int q9_memory_exclude(struct q9_memory_map *m,uint64_t base,uint64_t size)
{
    return m==&map && base==0x3c000000 && size==0x04000000;
}
static uint64_t probe(uint64_t address,int user)
{
    uint64_t result;
    if (user) __asm__ volatile("at s1e0r,%0"::"r"(address):"memory");
    else __asm__ volatile("at s1e1r,%0"::"r"(address):"memory");
    __asm__ volatile("isb; mrs %0,par_el1":"=r"(result));
    return result;
}
static int maps(uint64_t address,unsigned attr)
{
    uint64_t par=probe(address,0);
    return !(par&1) && (par>>56)==attr && (par & UINT64_C(0xfffffffff000))==address;
}
int test_mmu(void)
{
    map.count=1;
    if (q9_pi_mmu_reservations(&map)) return 1;
    map.range[0].end=0x3c000000;
    if (!q9_pi_mmu_reservations(&map)) return 2;
    q9_boot_memory_init(&env.memory);
    if (!q9_boot_memory_add(&env.memory,0,0x1000000,0,0x1000000,Q9_BOOT_RAM_BYTE|Q9_BOOT_RAM_EXEC,0)) return 3;
    q9a_enable_identity_mmu(&env);
    uint64_t control;
    __asm__ volatile("mrs %0,sctlr_el1":"=r"(control));
    if ((control&0x1005)!=0x1005) return 4;
    if (!maps(0x80000,255) || !maps(0x200000,255) || !maps(0x1000000,255)) return 5;
    if (!maps(Q9_PI_XHCI_POOL,68) || !maps(Q9_PI_MAILBOX_BUFFER,68) || !maps(0x3c000000,68)) return 6;
    if (!maps(0xfe000000,0) || !maps(Q9_PI_XHCI_CPU,0)) return 7;
    if (!(probe(0x2400000,0)&1) || !(probe(0x80000,1)&1) || !(probe(Q9_PI_XHCI_POOL,1)&1)) return 8;
    if ((probe(0x100000,1)&1) || (probe(0x1000000,1)&1)) return 9;
    return 0;
}
