/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_errno.c
 *
 * Description:  Host test of kernel_common/q9k_errno.h: verifies fixed Q9-System error numbers,
 *               alignment with q9k_arena.h return codes and uniqueness of every defined code.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>

#include "q9k_errno.h"
#include "q9k_arena.h"

static unsigned int g_checks;
static unsigned int g_failures;

/*-------------------------------------------------------------------------------------------------
 * Function:     check
 * Description:  Counts one check and reports a failing one.
 * Parameter:    int condition                    non-zero if the check passed
 *               const char *what                 description
 *               int line                         source line
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void check(int condition, const char *what, int line)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(cond) check((cond) ? 1 : 0, #cond, __LINE__)

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Verifies Q9-System error numbers, arena aliases and code uniqueness.
 * Parameter:    void                             no parameter
 * Return:       int                              0 if every check passed, else 1
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
    static const uint32_t all_codes[] = {
        Q9K_ERR_OK, Q9K_ERR_BADVEC, Q9K_ERR_PERMIT, Q9K_ERR_DIFFER,
        Q9K_ERR_EVNTID, Q9K_ERR_EVNF, Q9K_ERR_EVBUSY, Q9K_ERR_EVPARM,
        Q9K_ERR_NOTME, Q9K_ERR_WAITSIG, Q9K_ERR_SLOT, Q9K_ERR_USRST,
        Q9K_ERR_USNORST, Q9K_ERR_LOCKID, Q9K_ERR_NOLOCK, Q9K_ERR_BMID,
        Q9K_ERR_DIRFUL, Q9K_ERR_MEMFUL, Q9K_ERR_UNKSVC, Q9K_ERR_MODBSY,
        Q9K_ERR_BPADDR, Q9K_ERR_VCTBSY, Q9K_ERR_MNF, Q9K_ERR_NOCLK,
        Q9K_ERR_DELSP, Q9K_ERR_IPRCID, Q9K_ERR_PARAM, Q9K_ERR_NOCHLD,
        Q9K_ERR_ITRAP, Q9K_ERR_PRCABT, Q9K_ERR_PRCFUL, Q9K_ERR_KWNMOD,
        Q9K_ERR_BMCRC, Q9K_ERR_USIGP, Q9K_ERR_NEMOD, Q9K_ERR_BNAM,
        Q9K_ERR_BMHP, Q9K_ERR_NORAM, Q9K_ERR_DNE, Q9K_ERR_DEADLK,
        Q9K_ERR_EAGAIN, Q9K_ERR_TSTATE
    };
    size_t count = sizeof(all_codes) / sizeof(all_codes[0]);
    size_t i;
    size_t j;
    int unique = 1;

    /* Core codes shared across 68k, x86 and ARM64. */
    CHECK(Q9K_ERR_OK == 0x00U);
    CHECK(Q9K_ERR_PERMIT == 0xA4U);
    CHECK(Q9K_ERR_DIFFER == 0xA5U);
    CHECK(Q9K_ERR_BMID == 0xCDU);
    CHECK(Q9K_ERR_DIRFUL == 0xCEU);
    CHECK(Q9K_ERR_MEMFUL == 0xCFU);
    CHECK(Q9K_ERR_UNKSVC == 0xD0U);
    CHECK(Q9K_ERR_BPADDR == 0xD2U);
    CHECK(Q9K_ERR_MNF == 0xDDU);
    CHECK(Q9K_ERR_IPRCID == 0xE0U);
    CHECK(Q9K_ERR_PARAM == 0xE1U);
    CHECK(Q9K_ERR_NOCHLD == 0xE2U);
    CHECK(Q9K_ERR_PRCABT == 0xE4U);
    CHECK(Q9K_ERR_PRCFUL == 0xE5U);
    CHECK(Q9K_ERR_KWNMOD == 0xE7U);
    CHECK(Q9K_ERR_BMCRC == 0xE8U);
    CHECK(Q9K_ERR_BNAM == 0xEBU);
    CHECK(Q9K_ERR_BMHP == 0xECU);
    CHECK(Q9K_ERR_NORAM == 0xEDU);
    CHECK(Q9K_ERR_EAGAIN == 0x70001U);
    CHECK(Q9K_ERR_TSTATE == 0xB0001U);

    /* Arena return codes match q9k_errno.h. */
    CHECK(Q9K_ARENA_OK == Q9K_ERR_OK);
    CHECK(Q9K_ARENA_ERR_MEMFUL == Q9K_ERR_MEMFUL);
    CHECK(Q9K_ARENA_ERR_BPADDR == Q9K_ERR_BPADDR);
    CHECK(Q9K_ARENA_ERR_PARAM == Q9K_ERR_PARAM);

    /* Every error constant has a distinct numeric value. */
    for (i = 0U; i < count; ++i) {
        for (j = i + 1U; j < count; ++j) {
            if (all_codes[i] == all_codes[j])
                unique = 0;
        }
    }
    CHECK(unique);

    printf("kernel_common errno (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
