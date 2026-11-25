//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_strap.c
//
// Description:  Host test of Q$STrap (q9m68k_strap.c), mainly the evaluation of the initialization
//               table: the PC-relative address calculation and the vector-to-slot mapping. Both can
//               be wrong silently and then send an error case to an arbitrary address.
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

#define Q9_D_PROC               CELL(0x000)
#define Q9M_STRAP_SCRATCH_STACK CELL(0x020)
#define Q9M_STRAP_SCRATCH_TABLE CELL(0x040)
#define Q9M_STRAP_SCRATCH_ERROR CELL(0x060)
#define Q9M_STRAP_SCRATCH_OK    CELL(0x080)
#define Q9M_STRAP_SCRATCH_COUNT CELL(0x0A0)
#define Q9M_STRAP_SCRATCH_VEC   CELL(0x0C0)
#define Q9M_STRAP_SCRATCH_JUMP  CELL(0x0E0)

// The handler table has its own base (no clash with Q9_D_PROC) and a wider slot distance:
// Q9M_SetU32 stores 8 bytes on this host and would hit the next slot.
#define Q9M_PROCDESC_EXCEPT_OFF 0x100UL
#define Q9M_PROCDESC_EXSTK_OFF  0x140UL
#define Q9M_EXCEPT_STRIDE       8UL  // Q9_u32 has 8 bytes here

#include "q9m68k_strap.c"

static int failures;
static unsigned char g_desc[0x200];
static unsigned char g_table[64];

#define DESC  ((Q9_u32)(unsigned long)g_desc)
#define TABLE ((Q9_u32)(unsigned long)g_table)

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
// Function:     checkHex
// Description:  Like check, prints in hex.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkHex(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-62s = 0x%lx\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = 0x%lx (expected 0x%lx)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     reset
// Description:  Clears all test memory and sets the current process.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    memset(g_desc, 0, sizeof g_desc);
    memset(g_table, 0, sizeof g_table);
    Q9M_SetU32(Q9_D_PROC, DESC);
}

// Writes a table pair as the assembler builds it: dc.w <code>, <target-*-4> (relative to the
// pair start).
//-------------------------------------------------------------------------------------------------
// Function:     putEntry
// Description:  Writes a table entry.
// Parameter:    int idx
//               Q9_u16 code
//               long target
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putEntry(int idx, Q9_u16 code, long target)
{
    Q9_u32 at = TABLE + (Q9_u32)idx * 4UL;
    long rel = target - (long)(at + 4UL);
    *(volatile Q9_u16 *)at = code;
    *(volatile Q9_u16 *)(at + 2UL) = (Q9_u16)(short)rel;
}

//-------------------------------------------------------------------------------------------------
// Function:     putEnd
// Description:  Writes the end mark.
// Parameter:    int idx
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putEnd(int idx)
{
    *(volatile Q9_u16 *)(TABLE + (Q9_u32)idx * 4UL) = 0xFFFFU;
}

//-------------------------------------------------------------------------------------------------
// Function:     slotOf
// Description:  Handler slot of a vector.
// Parameter:    Q9_u32 vector
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 slotOf(Q9_u32 vector)
{
    return Q9M_GetU32(DESC + Q9M_PROCDESC_EXCEPT_OFF + (vector - 2UL) * Q9M_EXCEPT_STRIDE);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    printf("== Q$STrap ==\n");

    // PC-relative address: the routine is 4 bytes behind the pair start plus the stored distance.
    // A sign error sends the handler nowhere, and only in the error case.
    reset();
    putEntry(0, 16, (long)TABLE + 0x40);  // code 16 -> vector 4
    putEnd(1);
    check("an entry is taken over",
          (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), 1);
    checkHex("the handler address is resolved PC relative",
             slotOf(4), TABLE + 0x40);

    // A target BEFORE the table: negative distance.
    reset();
    putEntry(0, 16, (long)TABLE - 0x20);
    putEnd(1);
    Q9M_StrapInstall(DESC, TABLE, 0);
    checkHex("a negative distance is calculated right too",
             slotOf(4), TABLE - 0x20);

    // Vector -> slot mapping
    reset();
    putEntry(0, 8,  (long)TABLE + 0x100);  // bus error -> vector 2, slot 0
    putEntry(1, 44, (long)TABLE + 0x200);  // line 1111 -> vector 11, slot 9
    putEnd(2);
    check("both entries are taken over",
          (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), 2);
    checkHex("bus error is in the first slot", slotOf(2), TABLE + 0x100);
    checkHex("line 1111 in the last", slotOf(11), TABLE + 0x200);
    check("everything between stays empty", slotOf(6), 0);

    // The stack pointer is stored with the entry.
    reset();
    putEntry(0, 16, (long)TABLE + 0x40);
    putEnd(1);
    Q9M_StrapInstall(DESC, TABLE, 0x12340000UL);
    checkHex("the exception stack is stored with the entry",
             Q9M_GetU32(DESC + Q9M_PROCDESC_EXSTK_OFF + (4UL - 2UL) * Q9M_EXCEPT_STRIDE),
             0x12340000UL);

    // An existing entry is replaced, not doubled.
    reset();
    putEntry(0, 16, (long)TABLE + 0x40);
    putEnd(1);
    Q9M_StrapInstall(DESC, TABLE, 0);
    putEntry(0, 16, (long)TABLE + 0x80);
    Q9M_StrapInstall(DESC, TABLE, 0);
    checkHex("a second entry replaces the first", slotOf(4), TABLE + 0x80);

    // Refusals
    reset();
    putEntry(0, 4, (long)TABLE + 0x40);  // vector 1: cannot be caught
    putEnd(1);
    check("a vector below the range is refused",
          (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), (Q9_u32)-1L);

    reset();
    putEntry(0, 48, (long)TABLE + 0x40);  // vector 12: cannot be caught
    putEnd(1);
    check("a vector above the range likewise",
          (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), (Q9_u32)-1L);

    reset();
    putEntry(0, 17, (long)TABLE + 0x40);  // not a multiple of 4
    putEnd(1);
    check("an entry that cannot be a vector offset is refused",
          (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), (Q9_u32)-1L);

    reset();
    check("a null table pointer is refused",
          (Q9_u32)Q9M_StrapInstall(DESC, 0, 0), (Q9_u32)-1L);
    check("a null descriptor likewise",
          (Q9_u32)Q9M_StrapInstall(0, TABLE, 0), (Q9_u32)-1L);

    // An empty table is no error; it just enters nothing.
    reset();
    putEnd(0);
    check("an empty table is fine",
          (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), 0);

    // A table without end mark must not be read endlessly.
    reset();
    {
        int i;
        for (i = 0; i < 16; i++)
            putEntry(i, 16, (long)TABLE + 0x40);
        // The table has only 64 bytes: the bound reads into the memory behind it, finds no valid
        // entry and stops with a defined end.
        check("a table without end is bounded, not read endlessly",
              (Q9_u32)Q9M_StrapInstall(DESC, TABLE, 0), (Q9_u32)-1L);
    }

    // Lookup in the error case
    reset();
    putEntry(0, 16, (long)TABLE + 0x40);  // illegal instruction
    putEnd(1);
    Q9M_StrapInstall(DESC, TABLE, 0);
    checkHex("the handler is found by vector number",
             Q9M_StrapHandlerFor(DESC, 4), TABLE + 0x40);
    check("an exception without handler gives 0",
          Q9M_StrapHandlerFor(DESC, 5), 0);
    check("a vector outside the range gives 0",
          Q9M_StrapHandlerFor(DESC, 32), 0);
    check("a null descriptor gives 0", Q9M_StrapHandlerFor(0, 4), 0);

    // The bridges
    reset();
    putEntry(0, 16, (long)TABLE + 0x40);
    putEnd(1);
    Q9M_SetU32(Q9M_STRAP_SCRATCH_TABLE, TABLE);
    Q9M_SetU32(Q9M_STRAP_SCRATCH_STACK, 0);
    Q9M_SysSTrapImpl();
    check("bridge Q$STrap reports success", Q9M_GetU32(Q9M_STRAP_SCRATCH_OK), 1);
    check("and the number of entries", Q9M_GetU32(Q9M_STRAP_SCRATCH_COUNT), 1);

    Q9M_SetU32(Q9M_STRAP_SCRATCH_VEC, 4);
    Q9M_SysExcDispatchImpl();
    checkHex("the exception bridge names the jump target",
             Q9M_GetU32(Q9M_STRAP_SCRATCH_JUMP), TABLE + 0x40);

    Q9M_SetU32(Q9M_STRAP_SCRATCH_VEC, 5);
    Q9M_SysExcDispatchImpl();
    check("and 0 where no handler is entered",
          Q9M_GetU32(Q9M_STRAP_SCRATCH_JUMP), 0);

    Q9M_SetU32(Q9M_STRAP_SCRATCH_TABLE, 0);
    Q9M_SysSTrapImpl();
    check("bridge Q$STrap refuses a null pointer",
          Q9M_GetU32(Q9M_STRAP_SCRATCH_OK), 0);
    check("with $D2", Q9M_GetU32(Q9M_STRAP_SCRATCH_ERROR), 0xD2);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
