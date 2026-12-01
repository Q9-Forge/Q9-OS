//-------------------------------------------------------------------------------------------------
// File:         q9m68k_bitmap.c
//
// Description:  Bitmap services Q$SchBit ($12), Q$AllBit ($13) and Q$DelBit ($14). A set bit
//               is in use, a clear bit is free; bits are numbered 0..n-1. Q$SchBit finds a free
//               range, Q$AllBit takes it, Q$DelBit gives it back (a file manager keeps the
//               cluster use of a disk this way).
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
// Q$SchBit  in:  D0.w = first bit to search, D1.w = bits needed, A0 = bitmap start,
//                A1 = bitmap end + 1
//           out: D0.w = first bit found, D1.w = bits found
// Q$AllBit  in:  D0.w = first bit, D1.w = count, A0 = bitmap start
// Q$DelBit  as Q$AllBit, clears instead of sets
//
// Failure of Q$SchBit is special: carry is set, but D0.w/D1.w hold the start and size of the
// largest free block found, not an error number. The caller can then decide whether less is
// enough.
//
// Bit order: bit 0 is $80 in byte 0, bit 7 is $01, bit 8 is $80 in byte 1 (most significant
// bit first). This order is an assumption that is not yet confirmed against a running file
// manager; it is the same in all three calls and defined only in Q9M_BitMask, and the host
// test pins it down. While an external I/O manager installs its own handlers for these
// services, this code is not used; it serves the kernel without such a manager.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif

// Scratch cells for the assembler bridge (after the system clock at $1B20..$1B3F).
#ifndef Q9M_BITMAP_SCRATCH_START
#define Q9M_BITMAP_SCRATCH_START 0x1B40UL // Q9_u32: D0.w in/out
#define Q9M_BITMAP_SCRATCH_COUNT 0x1B44UL // Q9_u32: D1.w in/out
#define Q9M_BITMAP_SCRATCH_BASE  0x1B48UL // Q9_u32: A0 in
#define Q9M_BITMAP_SCRATCH_END   0x1B4CUL // Q9_u32: A1 in (Q$SchBit only)
#define Q9M_BITMAP_SCRATCH_ERROR 0x1B50UL // Q9_u32: D1.w out on error
#define Q9M_BITMAP_SCRATCH_OK    0x1B54UL // Q9_u32: 0/1
#endif

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitGetByte
// Description:  Reads one byte of a bitmap.
// Parameter:    Q9_u32 base                      bitmap start address
//               Q9_u32 index                     byte index
// Return:       Q9_u8                            byte
//-------------------------------------------------------------------------------------------------
static Q9_u8 Q9M_BitGetByte(Q9_u32 base, Q9_u32 index)
{
    return *(volatile Q9_u8 *)(base + index);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitSetByte
// Description:  Writes one byte of a bitmap.
// Parameter:    Q9_u32 base                      bitmap start address
//               Q9_u32 index                     byte index
//               Q9_u8 value                      new byte
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_BitSetByte(Q9_u32 base, Q9_u32 index, Q9_u8 value)
{
    *(volatile Q9_u8 *)(base + index) = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitMask
// Description:  Mask of a bit inside its byte; the only place that defines the bit order.
// Parameter:    Q9_u32 bit                       bit number
// Return:       Q9_u8                            mask
//-------------------------------------------------------------------------------------------------
static Q9_u8 Q9M_BitMask(Q9_u32 bit)
{
    return (Q9_u8)(0x80U >> (bit & 7U));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitmapTest
// Description:  Tells whether a bit is set (in use).
// Parameter:    Q9_u32 base                      bitmap start
//               Q9_u32 bit                       bit number
// Return:       int                              1 if set, else 0
//-------------------------------------------------------------------------------------------------
int Q9M_BitmapTest(Q9_u32 base, Q9_u32 bit)
{
    return (Q9M_BitGetByte(base, bit >> 3) & Q9M_BitMask(bit)) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitmapAllocate
// Description:  Q$AllBit: marks bits as in use. A count of 0 does nothing.
// Parameter:    Q9_u32 base                      bitmap start
//               Q9_u32 firstBit                  first bit
//               Q9_u32 count                     number of bits
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_BitmapAllocate(Q9_u32 base, Q9_u32 firstBit, Q9_u32 count)
{
    Q9_u32 bit;

    for (bit = firstBit; bit < firstBit + count; bit++) {
        Q9_u32 index = bit >> 3;
        Q9M_BitSetByte(base, index,
                       (Q9_u8)(Q9M_BitGetByte(base, index) | Q9M_BitMask(bit)));
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitmapDeallocate
// Description:  Q$DelBit: marks bits as free.
// Parameter:    Q9_u32 base                      bitmap start
//               Q9_u32 firstBit                  first bit
//               Q9_u32 count                     number of bits
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_BitmapDeallocate(Q9_u32 base, Q9_u32 firstBit, Q9_u32 count)
{
    Q9_u32 bit;

    for (bit = firstBit; bit < firstBit + count; bit++) {
        Q9_u32 index = bit >> 3;
        Q9M_BitSetByte(base, index,
                       (Q9_u8)(Q9M_BitGetByte(base, index) & (Q9_u8)~Q9M_BitMask(bit)));
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BitmapSearch
// Description:  Q$SchBit: finds the first free range of the requested length from firstBit on
//               (the first that fits, not the best).
// Parameter:    Q9_u32 base                      bitmap start
//               Q9_u32 endExclusive              address behind the last bitmap byte
//               Q9_u32 firstBit                  first bit to look at
//               Q9_u32 count                     bits needed
//               Q9_u32 *outStart                 receives the start of the range
//               Q9_u32 *outCount                 receives its length
// Return:       int                              1 = found (length = count); 0 = not found,
//                                                the outputs then hold the largest free block
//                                                (size 0 if there is none)
//-------------------------------------------------------------------------------------------------
int Q9M_BitmapSearch(Q9_u32 base, Q9_u32 endExclusive, Q9_u32 firstBit,
                     Q9_u32 count, Q9_u32 *outStart, Q9_u32 *outCount)
{
    Q9_u32 totalBits;
    Q9_u32 bit;
    Q9_u32 runStart = 0UL, runLength = 0UL;
    Q9_u32 bestStart = 0UL, bestLength = 0UL;

    *outStart = 0UL;
    *outCount = 0UL;

    // A null start or an empty/inverted range reads nothing and reports a failure with a
    // largest block of 0.
    if (base == 0UL || endExclusive <= base)
        return 0;
    totalBits = (endExclusive - base) * 8UL;
    if (firstBit >= totalBits)
        return 0;

    for (bit = firstBit; bit < totalBits; bit++) {
        if (Q9M_BitmapTest(base, bit)) {
            runLength = 0UL;
            continue;
        }
        if (runLength == 0UL)
            runStart = bit;
        runLength++;
        if (runLength > bestLength) {
            bestStart = runStart;
            bestLength = runLength;
        }
        if (count != 0UL && runLength >= count) {
            *outStart = runStart;
            *outCount = count;
            return 1;
        }
    }

    *outStart = bestStart;
    *outCount = bestLength;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSchBitImpl / Q9M_SysAllBitImpl / Q9M_SysDelBitImpl
// Description:  Bridges from the three assembler entries through the scratch cells. Q$SchBit
//               writes start and count back in both cases (on failure: the largest block).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSchBitImpl(void)
{
    Q9_u32 start = 0UL, found = 0UL;
    int ok = Q9M_BitmapSearch(Q9M_GetU32(Q9M_BITMAP_SCRATCH_BASE),
                              Q9M_GetU32(Q9M_BITMAP_SCRATCH_END),
                              Q9M_GetU32(Q9M_BITMAP_SCRATCH_START),
                              Q9M_GetU32(Q9M_BITMAP_SCRATCH_COUNT),
                              &start, &found);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_START, start);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_COUNT, found);
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_OK, (Q9_u32)ok);
}

void Q9M_SysAllBitImpl(void)
{
    Q9_u32 base = Q9M_GetU32(Q9M_BITMAP_SCRATCH_BASE);

    if (base == 0UL) {
        Q9M_SetU32(Q9M_BITMAP_SCRATCH_ERROR, Q9M_E_BPADDR);
        Q9M_SetU32(Q9M_BITMAP_SCRATCH_OK, 0UL);
        return;
    }
    Q9M_BitmapAllocate(base, Q9M_GetU32(Q9M_BITMAP_SCRATCH_START),
                       Q9M_GetU32(Q9M_BITMAP_SCRATCH_COUNT));
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_OK, 1UL);
}

void Q9M_SysDelBitImpl(void)
{
    Q9_u32 base = Q9M_GetU32(Q9M_BITMAP_SCRATCH_BASE);

    if (base == 0UL) {
        Q9M_SetU32(Q9M_BITMAP_SCRATCH_ERROR, Q9M_E_BPADDR);
        Q9M_SetU32(Q9M_BITMAP_SCRATCH_OK, 0UL);
        return;
    }
    Q9M_BitmapDeallocate(base, Q9M_GetU32(Q9M_BITMAP_SCRATCH_START),
                         Q9M_GetU32(Q9M_BITMAP_SCRATCH_COUNT));
    Q9M_SetU32(Q9M_BITMAP_SCRATCH_OK, 1UL);
}
