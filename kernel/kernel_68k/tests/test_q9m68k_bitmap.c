//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_bitmap.c
//
// Description:  Host test of Q$SchBit/Q$AllBit/Q$DelBit (q9m68k_bitmap.c).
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
typedef unsigned char  Q9_u8;

static unsigned char g_cells[0x200];
#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9M_BITMAP_SCRATCH_START CELL(0x000)
#define Q9M_BITMAP_SCRATCH_COUNT CELL(0x020)
#define Q9M_BITMAP_SCRATCH_BASE  CELL(0x040)
#define Q9M_BITMAP_SCRATCH_END   CELL(0x060)
#define Q9M_BITMAP_SCRATCH_ERROR CELL(0x080)
#define Q9M_BITMAP_SCRATCH_OK    CELL(0x0A0)

#include "q9m68k_bitmap.c"

static int failures;
static unsigned char g_map[8];
#define MAPBASE ((Q9_u32)(unsigned long)g_map)
#define MAPEND  (MAPBASE + sizeof g_map)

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
// Description:  Clears cells and bitmap.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    memset(g_map, 0, sizeof g_map);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 start, count;

    printf("== Bitmap calls Q$SchBit / Q$AllBit / Q$DelBit ==\n");

    // Bit order: a reasoned assumption (see q9m68k_bitmap.c), so it is checked explicitly.
    reset();
    Q9M_BitmapAllocate(MAPBASE, 0, 1);
    check("bit 0 is the most significant bit of byte 0", g_map[0], 0x80);
    reset();
    Q9M_BitmapAllocate(MAPBASE, 7, 1);
    check("bit 7 is the least significant bit of byte 0", g_map[0], 0x01);
    reset();
    Q9M_BitmapAllocate(MAPBASE, 8, 1);
    check("bit 8 is the most significant bit of byte 1", g_map[1], 0x80);
    check("and byte 0 stays untouched", g_map[0], 0x00);

    // Q$AllBit
    reset();
    Q9M_BitmapAllocate(MAPBASE, 4, 8);
    check("eight bits from 4 fill the rest of byte 0", g_map[0], 0x0F);
    check("and the upper half of byte 1", g_map[1], 0xF0);
    check("byte 2 stays free", g_map[2], 0x00);

    reset();
    Q9M_BitmapAllocate(MAPBASE, 3, 0);
    check("a count of 0 changes nothing", g_map[0], 0x00);

    // Bits already set stay set: allocating is not toggling.
    reset();
    Q9M_BitmapAllocate(MAPBASE, 0, 2);
    Q9M_BitmapAllocate(MAPBASE, 1, 2);
    check("overlapping allocation sets instead of toggling", g_map[0], 0xE0);

    // Q$DelBit
    reset();
    memset(g_map, 0xFF, sizeof g_map);
    Q9M_BitmapDeallocate(MAPBASE, 4, 8);
    check("freeing clears exactly the same bits", g_map[0], 0xF0);
    check("also across the byte border", g_map[1], 0x0F);
    check("and leaves the rest set", g_map[2], 0xFF);

    // Q$SchBit: the normal case
    reset();
    check("an empty bitmap finds at once",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 4, &start, &count), 1);
    check("right at the start", start, 0);
    check("in the requested length", count, 4);

    // Set bits at the start are skipped.
    reset();
    Q9M_BitmapAllocate(MAPBASE, 0, 5);
    check("set bits are skipped",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 4, &start, &count), 1);
    check("the range starts behind them", start, 5);

    // The search starts at firstBit even if there is room before it.
    reset();
    check("the search honours the start bit",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 20, 4, &start, &count), 1);
    check("and does not start before it", start, 20);

    // A gap that is too short is not taken.
    reset();
    Q9M_BitmapAllocate(MAPBASE, 3, 1);  // gap 0..2 is only 3 bits long
    check("a too short gap is skipped",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 4, &start, &count), 1);
    check("the range lies behind it", start, 4);

    // The FIRST fitting block wins, not the largest.
    reset();
    Q9M_BitmapAllocate(MAPBASE, 4, 1);  // free: 0..3 (4 bits), then 5..63
    check("the first fitting block wins, not the largest",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 4, &start, &count), 1);
    check("so the front one", start, 0);

    // Q$SchBit, the unusual failure: no error code but start and size of the largest block.
    reset();
    memset(g_map, 0xFF, sizeof g_map);
    Q9M_BitmapDeallocate(MAPBASE, 10, 3);  // largest free block: 3 bits from 10
    Q9M_BitmapDeallocate(MAPBASE, 40, 2);
    check("without a fitting block the search fails",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 8, &start, &count), 0);
    check("but names the largest block found", start, 10);
    check("with its size, no error code", count, 3);

    reset();
    memset(g_map, 0xFF, sizeof g_map);
    check("in a full bitmap the largest block is empty",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 1, &start, &count), 0);
    check("with size 0", count, 0);

    // The search must not run past the bitmap end.
    reset();
    check("a request larger than the bitmap fails",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 1000, &start, &count), 0);
    check("and reports the whole size as largest block",
          count, 8UL * 8UL);
    check("a start bit behind the end fails",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPEND, 64, 1, &start, &count), 0);
    check("an empty bitmap fails",
          (Q9_u32)Q9M_BitmapSearch(MAPBASE, MAPBASE, 0, 1, &start, &count), 0);
    check("a null pointer is refused before the bitmap access",
          (Q9_u32)Q9M_BitmapSearch(0, MAPEND, 0, 1, &start, &count), 0);
    check("the null pointer gives no free range",
          count, 0);
    check("a backwards range fails",
          (Q9_u32)Q9M_BitmapSearch(MAPEND, MAPBASE, 0, 1, &start, &count), 0);

    // The cycle the three calls are meant for.
    reset();
    Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 6, &start, &count);
    Q9M_BitmapAllocate(MAPBASE, start, count);
    check("after search and allocate the range is set",
          (Q9_u32)Q9M_BitmapTest(MAPBASE, start), 1);
    check("and the bit behind it still free",
          (Q9_u32)Q9M_BitmapTest(MAPBASE, start + count), 0);
    Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 6, &start, &count);
    check("the next search gives the range behind it", start, 6);
    Q9M_BitmapDeallocate(MAPBASE, 0, 6);
    Q9M_BitmapSearch(MAPBASE, MAPEND, 0, 6, &start, &count);
    check("after freeing again the front one", start, 0);

    // The bridges.
    reset();
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_BASE, MAPBASE);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_START, 2);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_COUNT, 3);
    Q9M_SysAllBitImpl();
    check("bridge Q$AllBit reports success", Q9M_GetU32(Q9M_BITMAP_SCRATCH_OK), 1);
    check("and really set the bits", g_map[0], 0x38);

    Q9M_SysDelBitImpl();
    check("bridge Q$DelBit reports success", Q9M_GetU32(Q9M_BITMAP_SCRATCH_OK), 1);
    check("and really cleared them", g_map[0], 0x00);

    // A null pointer is the only case these bridges refuse (else address 0 would be written).
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_BASE, 0);
    Q9M_SysAllBitImpl();
    check("bridge Q$AllBit refuses a null pointer",
          Q9M_GetU32(Q9M_BITMAP_SCRATCH_OK), 0);
    check("with $D2", Q9M_GetU32(Q9M_BITMAP_SCRATCH_ERROR), 0xD2);
    Q9M_SysDelBitImpl();
    check("bridge Q$DelBit likewise", Q9M_GetU32(Q9M_BITMAP_SCRATCH_OK), 0);

    reset();
    memset(g_map, 0xFF, sizeof g_map);
    Q9M_BitmapDeallocate(MAPBASE, 16, 4);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_BASE, MAPBASE);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_END, MAPEND);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_START, 0);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_COUNT, 4);
    Q9M_SysSchBitImpl();
    check("bridge Q$SchBit finds the range", Q9M_GetU32(Q9M_BITMAP_SCRATCH_OK), 1);
    check("and returns its start bit", Q9M_GetU32(Q9M_BITMAP_SCRATCH_START), 16);
    check("and the length", Q9M_GetU32(Q9M_BITMAP_SCRATCH_COUNT), 4);

    Q9M_SetU32(Q9M_BITMAP_SCRATCH_START, 0);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_COUNT, 9);
    Q9M_SysSchBitImpl();
    check("a too large request makes the bridge fail",
          Q9M_GetU32(Q9M_BITMAP_SCRATCH_OK), 0);
    check("but it returns the largest block, no error code",
          Q9M_GetU32(Q9M_BITMAP_SCRATCH_COUNT), 4);
    check("with its start bit", Q9M_GetU32(Q9M_BITMAP_SCRATCH_START), 16);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
