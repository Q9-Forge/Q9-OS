//-------------------------------------------------------------------------------------------------
// File:         q9m68k_blkmap.c
//
// Description:  Q$GBlkMp (callcode $19): report of the free system memory for tools such as a
//               memory status command. It only copies information out; the blocks it lists
//               must never be used directly (memory is requested with Q$SRqMem).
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
//
// Q$GBlkMp  in:  D0.l = address to begin reporting at, D1.l = buffer size, A0 = buffer
//           out: D0.l = smallest allocation size, D1.l = number of fragments,
//                D2.l = total RAM found at start, D3.l = free memory,
//                buffer = pairs {address, size} of 4 bytes each, ended by a zero pair
//
// Notes:
// - The free list is the one of the arena (q9m68k_arena.c): nodes {next, size} at the start of
//   each free block, next = 0 ends the list.
// - Total RAM is the value the boot ROM passes at entry (kept in Q9M_RamSize). It is the RAM of
//   the machine, not the part available to the arena.
// - Free neighbours are not merged yet, so "fragments" means list nodes; the free sum is exact.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif

// Smallest allocation size: the granularity the arena rounds to.
#ifndef Q9M_ALLOC_GRANULARITY
#define Q9M_ALLOC_GRANULARITY 16UL
#endif

#ifndef Q9_D_ARENA
#define Q9_D_ARENA      0x3FCUL
#endif
#ifndef Q9M_ARENA_HEAD
#define Q9M_ARENA_HEAD  (Q9_D_ARENA + 0x08UL)
#endif

#ifndef Q9M_RAMSIZE_ADDR
#define Q9M_RAMSIZE_ADDR 0x1B58UL
#endif

#ifndef Q9M_BLKMP_SCRATCH_BEGIN
#define Q9M_BLKMP_SCRATCH_BEGIN    0x1B5CUL // Q9_u32: D0.l in
#define Q9M_BLKMP_SCRATCH_BUFSIZE  0x1B60UL // Q9_u32: D1.l in
#define Q9M_BLKMP_SCRATCH_BUF      0x1B64UL // Q9_u32: A0 in
#define Q9M_BLKMP_SCRATCH_MINALLOC 0x1B68UL // Q9_u32: D0.l out
#define Q9M_BLKMP_SCRATCH_FRAGS    0x1B6CUL // Q9_u32: D1.l out
#define Q9M_BLKMP_SCRATCH_TOTALRAM 0x1B70UL // Q9_u32: D2.l out
#define Q9M_BLKMP_SCRATCH_FREERAM  0x1B74UL // Q9_u32: D3.l out
#define Q9M_BLKMP_SCRATCH_ERROR    0x1B78UL // Q9_u32: D1.w out
#define Q9M_BLKMP_SCRATCH_OK       0x1B7CUL // Q9_u32: 0/1
#endif

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif

// Fields of a free block. The step is sizeof(Q9_u32), not 4: on a 64-bit test host Q9_u32 is
// eight bytes wide.
#define Q9M_FB_NEXT(b) ((b) + 0UL * sizeof(Q9_u32))
#define Q9M_FB_SIZE(b) ((b) + 1UL * sizeof(Q9_u32))

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BlkMpCollect
// Description:  Walks the free list and writes the pairs into the buffer. Blocks below beginAt
//               are not reported and not counted. One pair of the buffer is always kept for
//               the closing zero pair; a buffer too small even for that is an error.
// Parameter:    Q9_u32 buf                       buffer
//               Q9_u32 bufSize                   buffer size in bytes
//               Q9_u32 beginAt                   lowest block address to report
//               Q9_u32 *outFrags                 receives the number of fragments
//               Q9_u32 *outFree                  receives the free bytes
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_BlkMpCollect(Q9_u32 buf, Q9_u32 bufSize, Q9_u32 beginAt,
                     Q9_u32 *outFrags, Q9_u32 *outFree, Q9_u16 *outError)
{
    Q9_u32 block = Q9M_GetU32(Q9M_ARENA_HEAD);
    Q9_u32 pairBytes = 2UL * sizeof(Q9_u32);
    Q9_u32 written = 0UL;
    Q9_u32 capacity;

    *outFrags = 0UL;
    *outFree = 0UL;

    if (buf == 0UL) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }
    if (bufSize < pairBytes) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }
    capacity = (bufSize / pairBytes) - 1UL;

    while (block != 0UL) {
        Q9_u32 size = Q9M_GetU32(Q9M_FB_SIZE(block));

        if (block >= beginAt) {
            (*outFrags)++;
            *outFree += size;
            if (written < capacity) {
                Q9M_SetU32(buf + written * pairBytes, block);
                Q9M_SetU32(buf + written * pairBytes + sizeof(Q9_u32), size);
                written++;
            }
        }
        block = Q9M_GetU32(Q9M_FB_NEXT(block));
    }

    // Closing entry: the whole pair is cleared, so a reader walking pair by pair stops cleanly.
    Q9M_SetU32(buf + written * pairBytes, 0UL);
    Q9M_SetU32(buf + written * pairBytes + sizeof(Q9_u32), 0UL);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysGBlkMpImpl
// Description:  Bridge from the assembler entry of Q$GBlkMp through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysGBlkMpImpl(void)
{
    Q9_u32 frags = 0UL, freeRam = 0UL;
    Q9_u16 err = 0U;

    Q9M_SetU32(Q9M_BLKMP_SCRATCH_OK, 0UL);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_MINALLOC, Q9M_ALLOC_GRANULARITY);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_TOTALRAM, Q9M_GetU32(Q9M_RAMSIZE_ADDR));

    if (!Q9M_BlkMpCollect(Q9M_GetU32(Q9M_BLKMP_SCRATCH_BUF),
                          Q9M_GetU32(Q9M_BLKMP_SCRATCH_BUFSIZE),
                          Q9M_GetU32(Q9M_BLKMP_SCRATCH_BEGIN),
                          &frags, &freeRam, &err)) {
        Q9M_SetU32(Q9M_BLKMP_SCRATCH_ERROR, (Q9_u32)err);
        return;
    }

    Q9M_SetU32(Q9M_BLKMP_SCRATCH_FRAGS, frags);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_FREERAM, freeRam);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_OK, 1UL);
}
