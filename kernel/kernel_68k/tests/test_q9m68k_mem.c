//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_mem.c
//
// Description:  Host test of q9m68k_mem.c (Q$Mem). Exit code 0 = all tests passed.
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

// Fake process descriptor and scratch block. On the host unsigned long has 64 bits: the real
// offsets $1B0/$1B4 are only 4 bytes apart and a 64-bit store would overlap, so the test puts
// them 8 bytes apart.
#define Q9M_PROCDESC_ALLOCBASE_OFF 0x40UL
#define Q9M_PROCDESC_ALLOCSIZE_OFF 0x48UL

static unsigned char g_fakeDesc[0x200];
static unsigned char g_fakeScratch[0x40];

#define Q9M_MemScratch_Request  ((unsigned long)(g_fakeScratch + 0x00))
#define Q9M_MemScratch_OutSize  ((unsigned long)(g_fakeScratch + 0x08))
#define Q9M_MemScratch_OutUpper ((unsigned long)(g_fakeScratch + 0x10))
#define Q9M_MemScratch_Error    ((unsigned long)(g_fakeScratch + 0x18))
#define Q9M_MemScratch_Ok       ((unsigned long)(g_fakeScratch + 0x20))

// The current process cell (Q9_D_PROC) as an own variable.
static unsigned long g_dProcCell;
#define Q9_D_PROC ((unsigned long)&g_dProcCell)

#include "q9m68k_mem.c"

static int g_failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               unsigned long got
//               unsigned long want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, unsigned long got, unsigned long want)
{
    if (got != want) {
        printf("FAIL %s: got=0x%lx want=0x%lx\n", label, got, want);
        g_failures++;
    } else {
        printf("ok   %s\n", label);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    unsigned long size, upper, error;
    int ok;
    unsigned long desc = (unsigned long)g_fakeDesc;

    // Process block: base $00040000, size $2000 -> upper bound $00042000.
    *(volatile unsigned long *)(desc + Q9M_PROCDESC_ALLOCBASE_OFF) = 0x00040000UL;
    *(volatile unsigned long *)(desc + Q9M_PROCDESC_ALLOCSIZE_OFF) = 0x00002000UL;

    // Case 1: information request (D0 = 0), the only supported form.
    size = 0; upper = 0; error = 0xDEADUL;
    ok = Q9M_ProcMem(desc, 0UL, &size, &upper, &error);
    checkU32("C1: success", (unsigned long)ok, 1UL);
    checkU32("C1: D0.l = size of the data area", size, 0x2000UL);
    checkU32("C1: A1 = upper bound (base + size)", upper, 0x42000UL);
    checkU32("C1: no error code", error, 0UL);

    // Case 2: growing is refused with $ED (no RAM).
    size = 0xAAUL; upper = 0xBBUL; error = 0;
    ok = Q9M_ProcMem(desc, 0x4000UL, &size, &upper, &error);
    checkU32("C2: grow -> failure", (unsigned long)ok, 0UL);
    checkU32("C2: error $ED", error, 0xEDUL);
    checkU32("C2: size reset to 0", size, 0UL);
    checkU32("C2: upper bound reset to 0", upper, 0UL);

    // Case 3: shrinking is refused as well (no partial return to the arena).
    size = 0xAAUL; upper = 0xBBUL; error = 0;
    ok = Q9M_ProcMem(desc, 0x1000UL, &size, &upper, &error);
    checkU32("C3: shrink -> failure", (unsigned long)ok, 0UL);
    checkU32("C3: error $ED", error, 0xEDUL);

    // Case 4: exactly the current size is a resize request too (D0 != 0) and fails.
    error = 0;
    ok = Q9M_ProcMem(desc, 0x2000UL, &size, &upper, &error);
    checkU32("C4: same size (D0 != 0) -> failure", (unsigned long)ok, 0UL);
    checkU32("C4: error $ED", error, 0xEDUL);

    // Case 5: no current process -> $E0.
    size = 0xAAUL; upper = 0xBBUL; error = 0;
    ok = Q9M_ProcMem(0UL, 0UL, &size, &upper, &error);
    checkU32("C5: no process -> failure", (unsigned long)ok, 0UL);
    checkU32("C5: error $E0", error, 0xE0UL);

    // Case 6: block of size 0: the base is reported as upper bound, no error.
    *(volatile unsigned long *)(desc + Q9M_PROCDESC_ALLOCBASE_OFF) = 0x00050000UL;
    *(volatile unsigned long *)(desc + Q9M_PROCDESC_ALLOCSIZE_OFF) = 0UL;
    size = 0xAAUL; upper = 0xBBUL; error = 0xDEADUL;
    ok = Q9M_ProcMem(desc, 0UL, &size, &upper, &error);
    checkU32("C6: success with an empty block", (unsigned long)ok, 1UL);
    checkU32("C6: size 0", size, 0UL);
    checkU32("C6: upper bound = base", upper, 0x50000UL);

    // Case 7: the scratch bridge writes all four output cells.
    *(volatile unsigned long *)(desc + Q9M_PROCDESC_ALLOCBASE_OFF) = 0x00060000UL;
    *(volatile unsigned long *)(desc + Q9M_PROCDESC_ALLOCSIZE_OFF) = 0x00000800UL;
    g_dProcCell = desc;
    *(volatile unsigned long *)Q9M_MemScratch_Request = 0UL;
    Q9M_SysFMemImpl();
    checkU32("C7: bridge reports success",
             *(volatile unsigned long *)Q9M_MemScratch_Ok, 1UL);
    checkU32("C7: bridge writes the size",
             *(volatile unsigned long *)Q9M_MemScratch_OutSize, 0x800UL);
    checkU32("C7: bridge writes the upper bound",
             *(volatile unsigned long *)Q9M_MemScratch_OutUpper, 0x60800UL);
    checkU32("C7: bridge reports no error",
             *(volatile unsigned long *)Q9M_MemScratch_Error, 0UL);

    // Case 8: bridge on error (resize through the scratch cell).
    *(volatile unsigned long *)Q9M_MemScratch_Request = 0x9000UL;
    Q9M_SysFMemImpl();
    checkU32("C8: bridge reports failure",
             *(volatile unsigned long *)Q9M_MemScratch_Ok, 0UL);
    checkU32("C8: bridge writes $ED",
             *(volatile unsigned long *)Q9M_MemScratch_Error, 0xEDUL);

    if (g_failures == 0) {
        printf("\nAll Q$Mem test cases passed.\n");
        return 0;
    }
    printf("\n%d test case(s) FAILED.\n", g_failures);
    return 1;
}
