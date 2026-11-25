//-------------------------------------------------------------------------------------------------
// File:         q9m68k_mmu.c
//
// Description:  Memory protection bookkeeping and the MMU build-mode gate. The flat kernel is
//               the only runnable mode until the 68030 PMMU backend is complete: hardware mode
//               fails initialization instead of starting with uninitialized root pointers or
//               page tables. The region table already keeps the rights per process.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9m68k_config.h"

typedef unsigned long  Q9M_MmuU32;
typedef unsigned short Q9M_MmuU16;

#define Q9M_MMU_PAGE_SIZE   0x1000UL
#define Q9M_MMU_PAGE_MASK   (Q9M_MMU_PAGE_SIZE - 1UL)
#define Q9M_MMU_MAX_REGIONS 128
#define Q9M_MMU_READ        0x01U
#define Q9M_MMU_WRITE       0x02U
#define Q9M_MMU_EXEC        0x04U

typedef struct {
    Q9M_MmuU32 base;
    Q9M_MmuU32 size;
    Q9M_MmuU16 pid;
    unsigned char rights;
    unsigned char used;
} Q9M_MmuRegion;

static Q9M_MmuRegion q9m_mmu_regions[Q9M_MMU_MAX_REGIONS];

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuReset
// Description:  Clears the region table.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MmuReset(void)
{
    Q9M_MmuU16 i;
    for (i = 0; i < Q9M_MMU_MAX_REGIONS; ++i)
        q9m_mmu_regions[i].used = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuRoundRange
// Description:  Rounds a byte range out to page boundaries; ranges that would wrap the 32-bit
//               address space are rejected.
// Parameter:    Q9M_MmuU32 address               start of the range
//               Q9M_MmuU32 size                  size in bytes
//               Q9M_MmuU32 *outBase              receives the page-aligned start
//               Q9M_MmuU32 *outSize              receives the page-aligned size
// Return:       int                              1 if valid, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_MmuRoundRange(Q9M_MmuU32 address, Q9M_MmuU32 size,
                             Q9M_MmuU32 *outBase, Q9M_MmuU32 *outSize)
{
    Q9M_MmuU32 end;
    Q9M_MmuU32 roundedEnd;

    if (size == 0 || address > 0xFFFFFFFFUL - size)
        return 0;
    end = address + size;
    roundedEnd = (end + Q9M_MMU_PAGE_MASK) & ~Q9M_MMU_PAGE_MASK;
    if (roundedEnd < end || roundedEnd < address)
        return 0;
    *outBase = address & ~Q9M_MMU_PAGE_MASK;
    *outSize = roundedEnd - *outBase;
    return *outSize != 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuOverlap
// Description:  Tells whether two ranges overlap.
// Parameter:    Q9M_MmuU32 a, asize              first range
//               Q9M_MmuU32 b, bsize              second range
// Return:       int                              nonzero if they overlap
//-------------------------------------------------------------------------------------------------
static int Q9M_MmuOverlap(Q9M_MmuU32 a, Q9M_MmuU32 asize,
                          Q9M_MmuU32 b, Q9M_MmuU32 bsize)
{
    return a < b + bsize && b < a + asize;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuPermit
// Description:  Adds one page-aligned region to the map of a process.
// Parameter:    Q9M_MmuU16 pid                   process id (not 0)
//               Q9M_MmuU32 address, size         range
//               unsigned char rights             Q9M_MMU_READ / _WRITE / _EXEC
// Return:       int                              0 ok, 1 bad range or rights, 2 overlap,
//                                                3 region table full
//-------------------------------------------------------------------------------------------------
int Q9M_MmuPermit(Q9M_MmuU16 pid, Q9M_MmuU32 address, Q9M_MmuU32 size,
                  unsigned char rights)
{
    Q9M_MmuU32 base, roundedSize;
    Q9M_MmuU16 i;
    int freeSlot = -1;

    if (pid == 0 || (rights & (Q9M_MMU_READ | Q9M_MMU_WRITE | Q9M_MMU_EXEC)) == 0
        || !Q9M_MmuRoundRange(address, size, &base, &roundedSize))
        return 1;
    for (i = 0; i < Q9M_MMU_MAX_REGIONS; ++i) {
        if (!q9m_mmu_regions[i].used) {
            if (freeSlot < 0)
                freeSlot = i;
            continue;
        }
        if (q9m_mmu_regions[i].pid == pid
            && Q9M_MmuOverlap(base, roundedSize,
                              q9m_mmu_regions[i].base,
                              q9m_mmu_regions[i].size))
            return 2;
    }
    if (freeSlot < 0)
        return 3;
    q9m_mmu_regions[freeSlot].base = base;
    q9m_mmu_regions[freeSlot].size = roundedSize;
    q9m_mmu_regions[freeSlot].pid = pid;
    q9m_mmu_regions[freeSlot].rights = rights
        & (Q9M_MMU_READ | Q9M_MMU_WRITE | Q9M_MMU_EXEC);
    q9m_mmu_regions[freeSlot].used = 1;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuProtect
// Description:  Removes one region of a process. Only an exact match is removed; partial
//               removal fails until page tables can be split.
// Parameter:    Q9M_MmuU16 pid                   process id
//               Q9M_MmuU32 address, size         range
// Return:       int                              0 ok, 1 bad range, 2 no such region
//-------------------------------------------------------------------------------------------------
int Q9M_MmuProtect(Q9M_MmuU16 pid, Q9M_MmuU32 address, Q9M_MmuU32 size)
{
    Q9M_MmuU32 base, roundedSize;
    Q9M_MmuU16 i;

    if (pid == 0 || !Q9M_MmuRoundRange(address, size, &base, &roundedSize))
        return 1;
    for (i = 0; i < Q9M_MMU_MAX_REGIONS; ++i) {
        if (q9m_mmu_regions[i].used && q9m_mmu_regions[i].pid == pid
            && q9m_mmu_regions[i].base == base
            && q9m_mmu_regions[i].size == roundedSize) {
            q9m_mmu_regions[i].used = 0;
            return 0;
        }
    }
    return 2;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuCheck
// Description:  Tells whether a whole range has the requested rights for a process.
// Parameter:    Q9M_MmuU16 pid                   process id
//               Q9M_MmuU32 address, size         range
//               unsigned char rights             rights needed
// Return:       int                              1 if allowed, else 0
//-------------------------------------------------------------------------------------------------
int Q9M_MmuCheck(Q9M_MmuU16 pid, Q9M_MmuU32 address, Q9M_MmuU32 size,
                 unsigned char rights)
{
    Q9M_MmuU32 base, roundedSize;
    Q9M_MmuU16 i;

    if (pid == 0 || !Q9M_MmuRoundRange(address, size, &base, &roundedSize))
        return 0;
    for (i = 0; i < Q9M_MMU_MAX_REGIONS; ++i) {
        if (q9m_mmu_regions[i].used && q9m_mmu_regions[i].pid == pid
            && base >= q9m_mmu_regions[i].base
            && roundedSize <= q9m_mmu_regions[i].size
            && (rights & q9m_mmu_regions[i].rights) == rights)
            return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MmuInit
// Description:  Initializes memory protection for the selected build mode.
// Parameter:    none
// Return:       int                              0 ok (flat mode), 1 mode not available
//-------------------------------------------------------------------------------------------------
int Q9M_MmuInit(void)
{
    Q9M_MmuReset();
#if defined(Q9M_MMU_FLAT)
    return 0;
#else
    // PMMU instructions and per-process root pointers are not implemented yet.
    return 1;
#endif
}
