//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_blkmap.c
//
// Description:  Host test of Q$GBlkMp (q9m68k_blkmap.c). The free list is built in an own array
//               instead of using q9m68k_arena.c: the test checks the translation of the list into
//               the outside format, not the allocator.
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

#include <stdio.h>
#include <string.h>

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

static unsigned char g_cells[0x400];
#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9_D_ARENA                 CELL(0x000)
#define Q9M_ARENA_HEAD             CELL(0x020)
#define Q9M_RAMSIZE_ADDR           CELL(0x040)
#define Q9M_BLKMP_SCRATCH_BEGIN    CELL(0x060)
#define Q9M_BLKMP_SCRATCH_BUFSIZE  CELL(0x080)
#define Q9M_BLKMP_SCRATCH_BUF      CELL(0x0A0)
#define Q9M_BLKMP_SCRATCH_MINALLOC CELL(0x0C0)
#define Q9M_BLKMP_SCRATCH_FRAGS    CELL(0x0E0)
#define Q9M_BLKMP_SCRATCH_TOTALRAM CELL(0x100)
#define Q9M_BLKMP_SCRATCH_FREERAM  CELL(0x120)
#define Q9M_BLKMP_SCRATCH_ERROR    CELL(0x140)
#define Q9M_BLKMP_SCRATCH_OK       CELL(0x160)

#include "q9m68k_blkmap.c"

static int failures;

// Free blocks; each is large enough for the two head fields {next, size} (8 bytes each here).
#define BLOCKS 4
static unsigned char g_blocks[BLOCKS][64];
static unsigned char g_buf[256];

#define BUFBASE ((Q9_u32)(unsigned long)g_buf)
#define BLK(i)  ((Q9_u32)(unsigned long)g_blocks[i])

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Compares a result with the expected value and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     reset
// Description:  Clears cells, blocks and output buffer (buffer filled with a visible pattern).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    memset(g_blocks, 0, sizeof g_blocks);
    memset(g_buf, 0xEE, sizeof g_buf);  // visible fill pattern
}

//-------------------------------------------------------------------------------------------------
// Function:     buildList
// Description:  Chains n blocks with the given sizes into a free list.
// Parameter:    int n
//               const Q9_u32 *sizes
// Return:       void
//-------------------------------------------------------------------------------------------------
static void buildList(int n, const Q9_u32 *sizes)
{
    int i;
    for (i = 0; i < n; i++) {
        Q9M_SetU32(Q9M_FB_SIZE(BLK(i)), sizes[i]);
        Q9M_SetU32(Q9M_FB_NEXT(BLK(i)), (i + 1 < n) ? BLK(i + 1) : 0UL);
    }
    Q9M_SetU32(Q9M_ARENA_HEAD, n > 0 ? BLK(0) : 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     pairAddr
// Description:  Address of pair i in the output buffer.
// Parameter:    int i
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 pairAddr(int i) { return Q9M_GetU32(BUFBASE + (Q9_u32)i * 2UL * sizeof(Q9_u32)); }
//-------------------------------------------------------------------------------------------------
// Function:     pairSize
// Description:  Size of pair i in the output buffer.
// Parameter:    int i
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 pairSize(int i) { return Q9M_GetU32(BUFBASE + (Q9_u32)i * 2UL * sizeof(Q9_u32) + sizeof(Q9_u32)); }

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 sizes[BLOCKS] = { 0x100, 0x200, 0x080, 0x400 };
    Q9_u32 frags, freeRam;
    Q9_u16 err;

    printf("== Q$GBlkMp ==\n");

    // The whole list, with plenty of buffer.
    reset();
    buildList(4, sizes);
    err = 0;
    check("the list is collected",
          (Q9_u32)Q9M_BlkMpCollect(BUFBASE, sizeof g_buf, 0, &frags, &freeRam, &err), 1);
    check("all four blocks are counted", frags, 4);
    check("the free sum is right", freeRam, 0x100 + 0x200 + 0x080 + 0x400);
    check("the first pair holds the block address", pairAddr(0), BLK(0));
    check("and the block size", pairSize(0), 0x100);
    check("the third pair likewise", pairAddr(2), BLK(2));
    check("with its size", pairSize(2), 0x080);
    check("a zero entry follows the last pair", pairAddr(4), 0);
    check("both fields cleared", pairSize(4), 0);

    // An empty free list is not an error but an answer.
    reset();
    Q9M_SetU32(Q9M_ARENA_HEAD, 0);
    err = 0;
    check("an empty free list is fine",
          (Q9_u32)Q9M_BlkMpCollect(BUFBASE, sizeof g_buf, 0, &frags, &freeRam, &err), 1);
    check("with zero fragments", frags, 0);
    check("and nothing free", freeRam, 0);
    check("the buffer starts with the zero entry", pairAddr(0), 0);

    // The start address limits the REPORT.
    reset();
    buildList(4, sizes);
    err = 0;
    Q9M_BlkMpCollect(BUFBASE, sizeof g_buf, BLK(2), &frags, &freeRam, &err);
    // The blocks above BLK(2) are blocks 2 and 3 (the test array is ascending).
    check("blocks before the start address are not reported", frags, 2);
    check("and do not count into the free sum", freeRam, 0x080 + 0x400);
    check("the first pair is the first reported block", pairAddr(0), BLK(2));

    // A small buffer: cut, but end it cleanly. The count is NOT cut: D1.l reports the fragments
    // of the system, not the ones in the buffer.
    reset();
    buildList(4, sizes);
    err = 0;
    check("a short buffer is no error",
          (Q9_u32)Q9M_BlkMpCollect(BUFBASE, 3UL * 2UL * sizeof(Q9_u32), 0,
                                   &frags, &freeRam, &err), 1);
    check("only two pairs are stored", pairAddr(2), 0);
    check("the second pair is still there", pairAddr(1), BLK(1));
    check("the fragment count stays the system's", frags, 4);
    check("and the free sum too", freeRam, 0x100 + 0x200 + 0x080 + 0x400);

    // Room for exactly one pair: only the zero entry fits.
    reset();
    buildList(4, sizes);
    err = 0;
    check("with room for exactly one pair",
          (Q9_u32)Q9M_BlkMpCollect(BUFBASE, 2UL * sizeof(Q9_u32), 0,
                                   &frags, &freeRam, &err), 1);
    check("only the end mark is there", pairAddr(0), 0);
    check("the answer is still right", frags, 4);

    // Refusals.
    reset();
    buildList(4, sizes);
    err = 0;
    check("a buffer without room for the end mark is refused",
          (Q9_u32)Q9M_BlkMpCollect(BUFBASE, 4, 0, &frags, &freeRam, &err), 0);
    check("with $D2", (Q9_u32)err, 0xD2);
    err = 0;
    check("a null pointer is refused",
          (Q9_u32)Q9M_BlkMpCollect(0, sizeof g_buf, 0, &frags, &freeRam, &err), 0);
    check("also with $D2", (Q9_u32)err, 0xD2);

    // The bridge.
    reset();
    buildList(4, sizes);
    Q9M_SetU32(Q9M_RAMSIZE_ADDR, 0x1000000);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_BUF, BUFBASE);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_BUFSIZE, sizeof g_buf);
    Q9M_SetU32(Q9M_BLKMP_SCRATCH_BEGIN, 0);
    Q9M_SysGBlkMpImpl();
    check("bridge reports success", Q9M_GetU32(Q9M_BLKMP_SCRATCH_OK), 1);
    check("and the smallest allocation",
          Q9M_GetU32(Q9M_BLKMP_SCRATCH_MINALLOC), 16);
    check("and the fragment count", Q9M_GetU32(Q9M_BLKMP_SCRATCH_FRAGS), 4);
    check("and the total memory", Q9M_GetU32(Q9M_BLKMP_SCRATCH_TOTALRAM), 0x1000000);
    check("and the free memory",
          Q9M_GetU32(Q9M_BLKMP_SCRATCH_FREERAM), 0x100 + 0x200 + 0x080 + 0x400);

    Q9M_SetU32(Q9M_BLKMP_SCRATCH_BUF, 0);
    Q9M_SysGBlkMpImpl();
    check("bridge refuses a null buffer", Q9M_GetU32(Q9M_BLKMP_SCRATCH_OK), 0);
    check("with $D2", Q9M_GetU32(Q9M_BLKMP_SCRATCH_ERROR), 0xD2);
    check("but still reports the total memory",
          Q9M_GetU32(Q9M_BLKMP_SCRATCH_TOTALRAM), 0x1000000);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
