/* Pi 400 SD loader only. Device drivers and the shared kernel continue to
 * use physical addresses. The VL805 PCIe aperture requires a 36-bit VA. */
#ifdef Q9A_IDENTITY_MMU
#include "../../../../native/boot_environment.h"
#include "../../platform.h"
#include "../../../../../driver/usb/pi400/pcie.h"
#include "../../../../core/fdt/memory.h"
#include "memory_layout.h"
#include "update_format.h"

#define BLOCK ((uint64_t)Q9A_IDENTITY_BLOCK_SIZE)
#define PAGE 4096U
#define TABLE UINT64_C(3)
#define LEAF (UINT64_C(1) | (UINT64_C(1) << 10))
#define XN ((UINT64_C(1) << 53) | (UINT64_C(1) << 54))
#define DEVICE (LEAF | XN)
#define NORMAL (LEAF | (3U << 8))
#define CACHED (NORMAL | (1U << 2))
#define SHARED (NORMAL | (2U << 2))
#define USER (1U << 6)
#define RO (1U << 7)
static uint64_t root[512] __attribute__((aligned(PAGE)));
static uint64_t ram[4][512] __attribute__((aligned(PAGE)));
static uint64_t pages[512] __attribute__((aligned(PAGE)));
static uint64_t pci[512] __attribute__((aligned(PAGE)));
static uint64_t gpu_start, gpu_limit;
extern int q9_pi_gpu_range(uint32_t *, uint32_t *);

int q9_pi_mmu_reservations(struct q9_memory_map *map)
{
    uint32_t base, size;
    if (!q9_pi_gpu_range(&base, &size) || base < Q9A_RESERVED_END || (uint64_t)base + size > Q9A_RAM_END ||
        !size)
        return 0;
    gpu_start = base & ~(BLOCK - 1);
    gpu_limit = ((uint64_t)base + size + BLOCK - 1) & ~(BLOCK - 1);
    if (!q9_memory_exclude(map, gpu_start, gpu_limit - gpu_start))
        return 0;
    /* Fail before starting any DMA if firmware reserved our shared block. */
    for (unsigned i = 0; i < map->count; ++i)
        if (map->range[i].start <= Q9_PI_SHARED_BASE &&
            map->range[i].end >= Q9_PI_SHARED_BASE + Q9_PI_SHARED_SIZE)
            return 1;
    return 0;
}

static uint64_t attributes(const struct q9a_boot_environment *env, uint64_t address)
{
    if (address >= 0xfc000000)
        return DEVICE;
    if (address >= gpu_start && address < gpu_limit)
        return SHARED | XN;
    if (address < Q9_UPDATE_STAGE)
        return CACHED;
    /* Keep the warm restart image, firmware requests and DMA out of cache.
     * The final 2 MiB also holds the privileged restart trampoline. */
    if (address < Q9A_RESERVED_END)
        return SHARED | (address == (Q9_UPDATE_JUMP & ~(BLOCK - 1)) ? 0 : XN);
    for (uint64_t i = 0; i < q9a_memory_count(env); ++i)
        if (address >= q9a_memory_start(env, i) && address + BLOCK <= q9a_memory_end(env, i))
            return CACHED | USER;
    return 0;
}

void q9a_enable_identity_mmu(const struct q9a_boot_environment *env)
{
    for (unsigned i = 0; i < 4; i++) {
        root[i] = (uintptr_t)ram[i] | TABLE;
        for (unsigned j = 0; j < 512; j++) {
            uint64_t address = ((uint64_t)i * 512 + j) * BLOCK;
            uint64_t attr = attributes(env, address);
            ram[i][j] = attr ? address | attr : 0;
        }
    }
    /* The SD module pool shares a block with the privileged loader. */
    for (unsigned i = 0; i < 512; i++) {
        unsigned p = i * PAGE;
        pages[i] = p | TABLE | CACHED;
        if (p >= Q9A_BOOT_POOL_ADDRESS)
            pages[i] |= USER | RO;
    }
    ram[0][0] = (uintptr_t)pages | TABLE;
    root[Q9_PI_XHCI_CPU >> 30] = (uintptr_t)pci | TABLE;
    pci[(Q9_PI_XHCI_CPU >> 21) & 511] = Q9_PI_XHCI_CPU | DEVICE;
    /* MAIR slots: Device-nGnRnE, normal WBWA, normal non-cacheable. */
    uint64_t mair = 0x44ff00,
             tcr = 28U | (1U << 8) | (1U << 10) | (3U << 12) | (1U << 23) | (UINT64_C(2) << 32);
    uint64_t control;
    __asm__ volatile("dsb sy; msr mair_el1,%0; msr tcr_el1,%1; msr ttbr0_el1,%2; isb;"
                     "tlbi vmalle1; ic iallu; dsb sy; isb" ::"r"(mair),
                     "r"(tcr), "r"((uintptr_t)root)
                     : "memory");
    __asm__ volatile("mrs %0,sctlr_el1" : "=r"(control));
    control |= 1U | (1U << 2) | (1U << 12);
    __asm__ volatile("msr sctlr_el1,%0; isb" ::"r"(control) : "memory");
}
#endif
