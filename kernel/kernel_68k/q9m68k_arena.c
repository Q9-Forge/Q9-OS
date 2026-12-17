//-------------------------------------------------------------------------------------------------
// File:         q9m68k_arena.c
//
// Description:  System memory allocator (arena): one first-fit free list with 16-byte
//               granularity. At boot the arena control block (system global $3FC) is an empty
//               self-referencing queue (q9m68k_cinit.c); Q9M_ArenaInit enters the free RAM once
//               its size is known.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-17| 0.11| Free list check: limit is the total RAM (Q9_D_TOTRAM), not 16 MB        | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// - The internal layout of the arena is not visible to any module; only the results of
//   Q$SRqMem/Q$SRtMem are. A single free list is therefore enough (no size classes).
// - Only the standard allocator exists; the buddy variant offered by q9m68k_config.h stops the
//   build with #error instead of building something wrong.
// - Free block: {next (0 = end), size including this header} at the start of the block. The
//   field step is sizeof(Q9_u32), never a literal 4: on a 64-bit test host Q9_u32 is 8 bytes.
// - Freed blocks are not merged with their neighbours yet.
// - All list changes run with interrupts locked (Q9M_IntLock/Q9M_IntUnlock): a timer interrupt
//   in the middle of an update followed by another allocator call would see a half-updated list.

#include "q9m68k_config.h"

#if !defined(Q9M_ALLOC_STANDARD)
#error "q9m68k_arena.c only implements Q9M_ALLOC_STANDARD; Q9M_ALLOC_BUDDY is missing"
#endif

typedef unsigned long Q9_u32;

#if defined(Q9M_MEMTRACE_ARENA)
extern void Q9M_MemTraceEmit(Q9_u32 operation,
                             Q9_u32 requested,
                             Q9_u32 address,
                             Q9_u32 size,
                             Q9_u32 error,
                             Q9_u32 freeHead);
#define Q9M_MEMTRACE_OP_ALLOC   3UL
#define Q9M_MEMTRACE_OP_FREE    4UL
#define Q9M_MEMTRACE_OP_LARGEST 5UL
#endif

// Arena control block (see q9m68k_sysglob.h). A host test overrides it with a writable buffer.
#ifndef Q9_D_ARENA
#define Q9_D_ARENA      0x3FC
#endif
// Head and tail of the free list at +$08/+$0C of the control block. A host test overrides them
// as well, because its wider Q9_u32 would make the two fields overlap.
#ifndef Q9M_ARENA_HEAD
#define Q9M_ARENA_HEAD  (Q9_D_ARENA + 0x08)  // head of the free list
#endif
#ifndef Q9M_ARENA_TAIL
#define Q9M_ARENA_TAIL  (Q9_D_ARENA + 0x0C)
#endif

#define Q9M_ALLOC_GRANULARITY 16
#define Q9M_MIN_SPLIT_REMAINDER 16 // smallest rest worth its own free block

extern Q9_u32 Q9M_IntLock(void);
extern void   Q9M_IntUnlock(Q9_u32 savedSr);

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetU32
// Description:  Reads a long from an absolute address.
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u32                           value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_GetU32(Q9_u32 addr)
{
    return *(volatile Q9_u32 *)addr;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetU32
// Description:  Writes a long to an absolute address.
// Parameter:    Q9_u32 addr                      address
//               Q9_u32 value                     value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SetU32(Q9_u32 addr, Q9_u32 value)
{
    *(volatile Q9_u32 *)addr = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RoundUp16
// Description:  Rounds a size up to the allocation granularity (16 bytes).
// Parameter:    Q9_u32 n                         size in bytes
// Return:       Q9_u32                           rounded size
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_RoundUp16(Q9_u32 n)
{
    return (n + (Q9M_ALLOC_GRANULARITY - 1)) & ~(Q9_u32)(Q9M_ALLOC_GRANULARITY - 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ArenaInit
// Description:  Enters one free memory block and replaces the empty state. Called once, early
//               at boot.
// Parameter:    Q9_u32 freeBase                  start, 16-byte aligned (boot constant)
//               Q9_u32 freeSize                  size, at least 16 bytes
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ArenaInit(Q9_u32 freeBase, Q9_u32 freeSize)
{
    if (freeSize < Q9M_MIN_SPLIT_REMAINDER)
        return;                        // too small for a free block header

    Q9M_SetU32(freeBase, 0);           // next = end of the list
    Q9M_SetU32(freeBase + sizeof(Q9_u32), freeSize);
    Q9M_SetU32(Q9M_ARENA_HEAD, freeBase);
    Q9M_SetU32(Q9M_ARENA_TAIL, freeBase);
}

#if defined(Q9M_MEMTRACE_ARENA)
// Free list check (development kernel with memory trace only). Runs at every allocation and
// release, before the change, with interrupts locked. Every node must be 16-byte aligned, at
// least 16 bytes long, inside the RAM (total RAM of the boot ROM, Q9_D_TOTRAM; 16 MB if it is
// not set), and no two nodes may overlap. Odd sizes are allowed
// (Q$SRtMem sometimes returns unrounded sizes). On the first violation it prints
// "M L r=<caller> a=<node> s=<size> e=<next>" and stops; the test timeout then triggers the
// emulator dump. A damage thus shows at the first operation after it happened.
#define Q9M_ARENA_AUDIT_MAX 256
#define Q9M_ARENA_TOTRAM    0x006CUL   // Q9_D_TOTRAM (q9m68k_sysglob.h): total RAM of the boot ROM
// No arrays on the stack: the kernel stack is small, and the compiler's stack check stops
// silently on overflow.
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ArenaAudit
// Description:  Checks the free list, stops the kernel on damage (see above).
// Parameter:    Q9_u32 where                     caller code (1 = alloc, 2 = free)
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ArenaAudit(Q9_u32 where)
{
    Q9_u32 node = Q9M_GetU32(Q9M_ARENA_HEAD);
    Q9_u32 count = 0, bad = 0, badNode = 0, badSize = 0, badNext = 0;
    Q9_u32 ramTop = Q9M_GetU32(Q9M_ARENA_TOTRAM);

    if (ramTop == 0)
        ramTop = 0x1000000UL;

    while (node != 0 && count < Q9M_ARENA_AUDIT_MAX && !bad) {
        Q9_u32 size = Q9M_GetU32(node + sizeof(Q9_u32));
        Q9_u32 next = Q9M_GetU32(node);
        Q9_u32 other, steps = 0;

        if ((node & 15UL) != 0 || size < 16UL || node + size > ramTop ||
            (next != 0 && ((next & 15UL) != 0 || next >= ramTop))) {
            bad = 1; badNode = node; badSize = size; badNext = next;
            break;
        }
        // overlap with one of the following nodes
        other = next;
        while (other != 0 && steps < Q9M_ARENA_AUDIT_MAX) {
            Q9_u32 osize = Q9M_GetU32(other + sizeof(Q9_u32));
            if (other == node || (node < other + osize && other < node + size)) {
                bad = 2; badNode = node; badSize = size; badNext = other;
                break;
            }
            other = Q9M_GetU32(other);
            steps++;
        }
        node = next;
        count++;
    }
    if (bad) {
        Q9M_MemTraceEmit(0x20UL + bad, where, badNode, badSize, badNext, count);
        for (;;)
            ;
    }
}
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocMem
// Description:  First-fit allocation; the size is rounded up to 16 bytes. A rest of at least 16
//               bytes stays free, a smaller one is handed out with the block.
// Parameter:    Q9_u32 requestedSize             size in bytes
// Return:       Q9_u32                           block address, 0 if no block is large enough
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_AllocMem(Q9_u32 requestedSize)
{
    Q9_u32 needed = Q9M_RoundUp16(requestedSize);
    Q9_u32 prevAddr = 0;
    Q9_u32 curAddr;
    Q9_u32 result = 0;
#if defined(Q9M_MEMTRACE_ARENA)
    Q9_u32 headAfter;
#endif
    Q9_u32 savedSr = Q9M_IntLock();   // the whole function is a critical section

#if defined(Q9M_MEMTRACE_ARENA)
    Q9M_ArenaAudit(1UL);
#endif
    curAddr = Q9M_GetU32(Q9M_ARENA_HEAD);
    while (curAddr != 0) {
        Q9_u32 curSize = Q9M_GetU32(curAddr + sizeof(Q9_u32));
        Q9_u32 curNext = Q9M_GetU32(curAddr);

        if (curSize >= needed) {
            Q9_u32 remainder = curSize - needed;

            if (remainder >= Q9M_MIN_SPLIT_REMAINDER) {
                // Split: the front part is handed out, the rest stays free.
                Q9_u32 newFreeAddr = curAddr + needed;
                Q9M_SetU32(newFreeAddr, curNext);
                Q9M_SetU32(newFreeAddr + sizeof(Q9_u32), remainder);
                if (prevAddr == 0)
                    Q9M_SetU32(Q9M_ARENA_HEAD, newFreeAddr);
                else
                    Q9M_SetU32(prevAddr, newFreeAddr);
                if (curNext == 0)
                    Q9M_SetU32(Q9M_ARENA_TAIL, newFreeAddr);
            } else {
                // Rest too small for a free block: hand out the whole block.
                if (prevAddr == 0)
                    Q9M_SetU32(Q9M_ARENA_HEAD, curNext);
                else
                    Q9M_SetU32(prevAddr, curNext);
                if (curNext == 0)
                    Q9M_SetU32(Q9M_ARENA_TAIL, prevAddr);
            }

            result = curAddr;
            break;
        }

        prevAddr = curAddr;
        curAddr = curNext;
    }

    Q9M_IntUnlock(savedSr);
#if defined(Q9M_MEMTRACE_ARENA)
    headAfter = Q9M_GetU32(Q9M_ARENA_HEAD);
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_ALLOC, requestedSize, result, needed,
                     0UL, headAfter);
#endif
    return result;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocLargest
// Description:  For Q$SRqMem with D0.l = -1: hands out the largest free block as a whole (no
//               split; the caller wants as much as possible).
// Parameter:    Q9_u32 *outSize                  receives the real block size (0 if empty)
// Return:       Q9_u32                           block address, 0 if the arena is empty
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_AllocLargest(Q9_u32 *outSize)
{
    Q9_u32 prevAddr = 0;
    Q9_u32 curAddr;
    Q9_u32 bestAddr = 0, bestSize = 0, bestPrev = 0, bestNext = 0;
#if defined(Q9M_MEMTRACE_ARENA)
    Q9_u32 headAfter;
#endif
    Q9_u32 savedSr = Q9M_IntLock();

    curAddr = Q9M_GetU32(Q9M_ARENA_HEAD);
    while (curAddr != 0) {
        Q9_u32 curSize = Q9M_GetU32(curAddr + sizeof(Q9_u32));
        Q9_u32 curNext = Q9M_GetU32(curAddr);

        if (curSize > bestSize) {
            bestSize = curSize;
            bestAddr = curAddr;
            bestPrev = prevAddr;
            bestNext = curNext;
        }

        prevAddr = curAddr;
        curAddr = curNext;
    }

    if (bestAddr != 0) {
        if (bestPrev == 0)
            Q9M_SetU32(Q9M_ARENA_HEAD, bestNext);
        else
            Q9M_SetU32(bestPrev, bestNext);
        if (bestNext == 0)
            Q9M_SetU32(Q9M_ARENA_TAIL, bestPrev);
    }

    Q9M_IntUnlock(savedSr);
#if defined(Q9M_MEMTRACE_ARENA)
    headAfter = Q9M_GetU32(Q9M_ARENA_HEAD);
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_LARGEST, 0xFFFFFFFFUL, bestAddr,
                     bestSize, 0UL, headAfter);
#endif
    *outSize = bestSize;
    return bestAddr;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FreeMem
// Description:  Returns a block to the front of the free list. The caller keeps address and
//               size (there is no hidden header). The size is rounded up like at allocation,
//               because callers return the unrounded size; a block below 16 bytes is lost.
// Parameter:    Q9_u32 addr                      block address
//               Q9_u32 size                      block size
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_FreeMem(Q9_u32 addr, Q9_u32 size)
{
    Q9_u32 oldHead;
    Q9_u32 savedSr;

    size = Q9M_RoundUp16(size);
    if (size < Q9M_MIN_SPLIT_REMAINDER)
        return;                        // nothing to free (the list is untouched, so no lock)

    savedSr = Q9M_IntLock();
    oldHead = Q9M_GetU32(Q9M_ARENA_HEAD);
#if defined(Q9M_MEMTRACE_ARENA)
    Q9M_ArenaAudit(2UL);
    // Log before the change: with an already damaged head the later event might never appear.
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_FREE, size, addr, size, oldHead,
                     oldHead);
#endif
    Q9M_SetU32(addr, oldHead);
    Q9M_SetU32(addr + sizeof(Q9_u32), size);
    Q9M_SetU32(Q9M_ARENA_HEAD, addr);
    if (oldHead == 0)
        Q9M_SetU32(Q9M_ARENA_TAIL, addr);
    Q9M_IntUnlock(savedSr);
}
