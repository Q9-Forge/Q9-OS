//-------------------------------------------------------------------------------------------------
// File:         q9k_bootinfo.c
//
// Description:  Multiboot 1 information parser: feeds usable RAM above the kernel image into the
//               arena and records the boot module ranges for the module scan.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_boot.h"
struct q9x_boot_handoff *Q9X_LoaderPrepare(uint32_t signature, uint32_t info_address);
#include "q9k_string.h"
static struct q9x_boot_handoff handoff;
static int invalid;

#define MB_LOADER_SIG    0x2BADB002U
#define MB_INFO_MEMORY   0x00000001U    /* mem_lower/mem_upper valid */
#define MB_INFO_CMDLINE  0x00000004U
#define MB_INFO_MODS     0x00000008U
#define MB_INFO_MMAP     0x00000040U
#define MB_MMAP_RAM      1U             /* usable RAM entry type */

#define LOW_LIMIT        0x00100000U    /* RAM below 1 MiB is not used */
#define HIGH_LIMIT       0xFFFFF000U    /* clip regions below 4 GiB */
#define PAGE_SIZE        4096U

/* Multiboot information structure (fields used by the kernel). */
typedef struct {
    uint32_t flags;
    uint32_t mem_lower, mem_upper;      /* KiB */
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count, mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length, mmap_addr;
} MbInfo;

/* Boot module descriptor. */
typedef struct {
    uint32_t start, end;
    uint32_t string;
    uint32_t reserved;
} MbModule;

/* Memory map entry; "size" does not include itself. */
typedef struct __attribute__((packed)) {
    uint32_t size;
    uint64_t base;
    uint64_t length;
    uint32_t type;
} MbMmapEntry;

extern uint8_t __kernel_file_end[], __kernel_end[];
extern uint8_t Q9X_KernelModule[];

//-------------------------------------------------------------------------------------------------
// Function:     reserve
// Description:  Raise *top to the end of [address, address+length) if that is higher.
// Parameter:    uint32_t *top                    highest used address so far
//               uint32_t address                 address
//               uint32_t length                  length in bytes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void reserve(uint32_t *top, uint32_t address, uint32_t length)
{
    if (address + length > *top && address + length >= address)
        *top = address + length;
}

//-------------------------------------------------------------------------------------------------
// Function:     add_ram
// Description:  Give the part of a RAM region that lies above the reserved boot area to the arena.
// Parameter:    uint32_t start                   first address of the region
//               uint32_t end                     first address after the region
//               uint32_t reserved_top            first address not used by kernel image or boot
//                                                data
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void add_ram(uint32_t start, uint32_t end, uint32_t reserved_top)
{
    if (start < reserved_top)
        start = reserved_top;
    start=(start+15U)&~15U;end&=~15U;
    if (end > start && !q9_boot_memory_add(&handoff.memory,0,start,0,end-start,Q9_BOOT_RAM_BYTE,0))invalid=1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_BootInfoInit
// Description:  Evaluate the Multiboot information. Everything the loader placed above 1 MiB
//               (kernel, modules, info structures) is treated as one reserved area; RAM above it
//               goes to the arena.
// Parameter:    uint32_t signature               value of EAX at kernel entry
//               uint32_t info_address            value of EBX at kernel entry
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM (not a Multiboot boot) or
//                                                Q9_ERR_NORAM.
//-------------------------------------------------------------------------------------------------
struct q9x_boot_handoff *Q9X_LoaderPrepare(uint32_t signature, uint32_t info_address)
{
    const MbInfo *info = (const MbInfo *)info_address;
    uint32_t reserved_top = (uint32_t)__kernel_end;
    uint32_t i;

    if (signature != MB_LOADER_SIG || info == NULL)
        return 0;

    q9_boot_memory_init(&handoff.memory);
    handoff.range_count=0;invalid=0;
    /* The Multiboot-loaded kernel image is also a native Q9 system module.
     * Its header starts after the Multiboot header at the same loaded address. */
    if ((uint32_t)__kernel_file_end <= (uint32_t)Q9X_KernelModule ||
        handoff.range_count >= Q9X_LOADER_RANGES)
        return 0;
    handoff.ranges[handoff.range_count].base = (uint32_t)Q9X_KernelModule;
    handoff.ranges[handoff.range_count].size = (uint32_t)__kernel_file_end -
                                               (uint32_t)Q9X_KernelModule;
    ++handoff.range_count;
    /* Step 1: find the end of everything the loader put into RAM. */
    reserve(&reserved_top, info_address, sizeof(*info));
    if ((info->flags & MB_INFO_CMDLINE) != 0U)
        reserve(&reserved_top, info->cmdline,
                (uint32_t)strlen((const char *)info->cmdline) + 1U);
    if ((info->flags & MB_INFO_MMAP) != 0U)
        reserve(&reserved_top, info->mmap_addr, info->mmap_length);
    if ((info->flags & MB_INFO_MODS) != 0U) {
        const MbModule *module = (const MbModule *)info->mods_addr;

        if(info->mods_count>=Q9X_LOADER_RANGES || info->mods_addr>UINT32_MAX-info->mods_count*sizeof(*module))return 0;
        reserve(&reserved_top, info->mods_addr,
                info->mods_count * (uint32_t)sizeof(*module));
        for (i = 0U; i < info->mods_count; ++i) {
            if(module[i].end<module[i].start)return 0;
            reserve(&reserved_top, module[i].start,
                    module[i].end - module[i].start);
            if (module[i].string != 0U)
                reserve(&reserved_top, module[i].string,
                        (uint32_t)strlen((const char *)module[i].string) + 1U);
            /* Remember the range for the module directory scan. */
            if (handoff.range_count < Q9X_LOADER_RANGES) {
                struct q9x_boot_range *range = &handoff.ranges[handoff.range_count++];

                range->base = module[i].start;
                range->size = module[i].end - module[i].start;
            }
        }
    }
    if(reserved_top>HIGH_LIMIT)return 0;
    reserved_top = (reserved_top + (PAGE_SIZE - 1U)) & ~(PAGE_SIZE - 1U);

    /* Step 2: hand usable RAM to the arena. */
    if ((info->flags & MB_INFO_MMAP) != 0U) {
        uint32_t offset = 0U;
        if(info->mmap_addr>UINT32_MAX-info->mmap_length)return 0;

        while (offset + sizeof(MbMmapEntry) <= info->mmap_length) {
            const MbMmapEntry *entry =
                (const MbMmapEntry *)(info->mmap_addr + offset);
            uint64_t end = entry->base + entry->length;

            if(entry->size<20 || entry->size>info->mmap_length-offset-4 || end<entry->base)return 0;
            offset += entry->size + 4U;
            if (entry->type != MB_MMAP_RAM || entry->base >= HIGH_LIMIT)
                continue;
            if (end > HIGH_LIMIT || end < entry->base)
                end = HIGH_LIMIT;

            if (end > LOW_LIMIT)
                add_ram(entry->base < LOW_LIMIT ? LOW_LIMIT
                            : (uint32_t)entry->base,
                        (uint32_t)end, reserved_top);
        }
    } else if ((info->flags & MB_INFO_MEMORY) != 0U) {
        if(info->mem_upper>(HIGH_LIMIT-LOW_LIMIT)/1024U)return 0;
        /* Firmware-reported fallback: one block of extended memory starting at 1 MiB. */

        add_ram(LOW_LIMIT, LOW_LIMIT + info->mem_upper * 1024U, reserved_top);
    }

    return !invalid && q9_boot_memory_valid(&handoff.memory,0,HIGH_LIMIT,16)?&handoff:0;
}
