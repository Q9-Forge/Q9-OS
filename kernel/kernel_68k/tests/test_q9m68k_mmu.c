//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_mmu.c
//
// Description:  Host test of the MMU region ledger (q9m68k_mmu.c).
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
#include "q9m68k_config.h"
#include "q9m68k_mmu.c"

static int failures;

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Prints the result of a check and counts failures.
// Parameter:    const char *name
//               int condition
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *name, int condition)
{
    if (condition)
        printf("[OK]   %s\n", name);
    else {
        printf("[FAIL] %s\n", name);
        ++failures;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all checks.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9M_MmuReset();
    check("page-aligned Permit succeeds",
          Q9M_MmuPermit(1, 0x1203UL, 0x100UL, Q9M_MMU_READ | Q9M_MMU_WRITE) == 0);
    check("rounded region permits a full page read",
          Q9M_MmuCheck(1, 0x1000UL, 0x1000UL, Q9M_MMU_READ));
    check("missing write permission is rejected",
          !Q9M_MmuCheck(1, 0x1000UL, 0x1000UL, Q9M_MMU_EXEC));
    check("overlap is rejected",
          Q9M_MmuPermit(1, 0x1800UL, 0x100UL, Q9M_MMU_READ) == 2);
    check("different processes have independent maps",
          Q9M_MmuPermit(2, 0x1000UL, 0x1000UL, Q9M_MMU_EXEC) == 0
          && Q9M_MmuCheck(2, 0x1000UL, 0x1000UL, Q9M_MMU_EXEC));
    check("exact Protect removes the region",
          Q9M_MmuProtect(1, 0x1000UL, 0x1000UL) == 0
          && !Q9M_MmuCheck(1, 0x1000UL, 1, Q9M_MMU_READ));
    check("range wraparound is rejected",
          Q9M_MmuPermit(3, 0xFFFFFFF0UL, 0x40UL, Q9M_MMU_READ) == 1);
    check("partial Protect is rejected rather than over-unmapping",
          Q9M_MmuPermit(3, 0x4000UL, 0x2000UL, Q9M_MMU_READ) == 0
          && Q9M_MmuProtect(3, 0x5000UL, 0x1000UL) == 2
          && Q9M_MmuCheck(3, 0x4000UL, 0x2000UL, Q9M_MMU_READ));

    if (failures == 0)
        printf("ALL TESTS PASSED\n");
    return failures != 0;
}
