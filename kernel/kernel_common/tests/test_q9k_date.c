/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_date.c
 *
 * Description:  Host test of kernel_common/q9k_date: leap years (1900, 2000, 2024, 2100, pre-1582
 *               Julian), month lengths, strict validation (including 5..14 Oct 1582 gap), known
 *               Julian day numbers and weekdays, multi-century date -> Julian -> date roundtrip,
 *               and packed Q$Julian / Q$Gregor conversions.
 * Owner:        afoe / gud
 * Version:      0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Add 32-bit overflow and boundary tests for year and Julian inputs        | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>

#include "q9k_date.h"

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
 * Function:     test_calendar_rules
 * Description:  Tests leap years, month lengths and date/time validation.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_calendar_rules(void)
{
    /* Leap years: Gregorian (1582+) and Julian (<1582). */
    CHECK(q9k_date_is_leap_year(1900U) == Q9K_FALSE);
    CHECK(q9k_date_is_leap_year(2000U) == Q9K_TRUE);
    CHECK(q9k_date_is_leap_year(2024U) == Q9K_TRUE);
    CHECK(q9k_date_is_leap_year(2025U) == Q9K_FALSE);
    CHECK(q9k_date_is_leap_year(2100U) == Q9K_FALSE);
    CHECK(q9k_date_is_leap_year(2400U) == Q9K_TRUE);
    CHECK(q9k_date_is_leap_year(1500U) == Q9K_TRUE);   /* Julian rule before 1582 */

    /* Days in month. */
    CHECK(q9k_date_days_in_month(2024U, 2U) == 29U);
    CHECK(q9k_date_days_in_month(1900U, 2U) == 28U);
    CHECK(q9k_date_days_in_month(2000U, 2U) == 29U);
    CHECK(q9k_date_days_in_month(2100U, 2U) == 28U);
    CHECK(q9k_date_days_in_month(2026U, 4U) == 30U);
    CHECK(q9k_date_days_in_month(2026U, 12U) == 31U);
    CHECK(q9k_date_days_in_month(2026U, 0U) == 0U);
    CHECK(q9k_date_days_in_month(2026U, 13U) == 0U);

    /* Strict date validation (including Oct 1582 transition gap). */
    CHECK(q9k_date_is_valid(2024U, 2U, 29U) == Q9K_TRUE);
    CHECK(q9k_date_is_valid(1900U, 2U, 29U) == Q9K_FALSE);
    CHECK(q9k_date_is_valid(2000U, 2U, 29U) == Q9K_TRUE);
    CHECK(q9k_date_is_valid(2100U, 2U, 29U) == Q9K_FALSE);
    CHECK(q9k_date_is_valid(2026U, 4U, 31U) == Q9K_FALSE);
    CHECK(q9k_date_is_valid(2026U, 1U, 0U) == Q9K_FALSE);
    CHECK(q9k_date_is_valid(1582U, 10U, 4U) == Q9K_TRUE);
    CHECK(q9k_date_is_valid(1582U, 10U, 5U) == Q9K_FALSE);
    CHECK(q9k_date_is_valid(1582U, 10U, 14U) == Q9K_FALSE);
    CHECK(q9k_date_is_valid(1582U, 10U, 15U) == Q9K_TRUE);

    /* Time validation. */
    CHECK(q9k_time_is_valid(0U, 0U, 0U) == Q9K_TRUE);
    CHECK(q9k_time_is_valid(23U, 59U, 59U) == Q9K_TRUE);
    CHECK(q9k_time_is_valid(24U, 0U, 0U) == Q9K_FALSE);
    CHECK(q9k_time_is_valid(12U, 60U, 0U) == Q9K_FALSE);
    CHECK(q9k_time_is_valid(12U, 0U, 60U) == Q9K_FALSE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_julian_and_roundtrip
 * Description:  Tests fixed Q9 day numbers, weekdays, Gregorian transition continuity and a
 *               multi-century day-by-day roundtrip (1582..2105).
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_julian_and_roundtrip(void)
{
    uint32_t j_1970 = q9k_date_to_julian(1970U, 1U, 1U);
    uint32_t j_oct4 = q9k_date_to_julian(1582U, 10U, 4U);
    uint32_t j_oct15 = q9k_date_to_julian(1582U, 10U, 15U);
    uint32_t j_2000 = q9k_date_to_julian(2000U, 2U, 29U);
    uint32_t j_2026 = q9k_date_to_julian(2026U, 12U, 6U);
    uint32_t y;
    uint32_t m;
    uint32_t d;
    uint32_t prev_j;
    int roundtrip_ok = 1;

    CHECK(j_1970 == Q9K_DATE_EPOCH_1970);
    CHECK(q9k_date_weekday(j_1970) == 4U);   /* 1 Jan 1970 was Thursday */
    CHECK(j_oct15 == Q9K_DATE_GREGORIAN_START);
    CHECK(j_oct4 + 1U == j_oct15);           /* 4 Oct 1582 immediately precedes 15 Oct 1582 */
    CHECK(q9k_date_weekday(j_2000) == 2U);   /* 29 Feb 2000 was Tuesday */
    CHECK(q9k_date_weekday(j_2026) == 0U);   /* 6 Dec 2026 is Sunday */
    CHECK(q9k_date_to_julian(2026U, 0U, 1U) == 0U);
    CHECK(q9k_date_to_julian(2026U, 13U, 1U) == 0U);
    CHECK(q9k_date_to_julian(2026U, 1U, 0U) == 0U);
    CHECK(q9k_date_to_julian(2026U, 1U, 32U) == 0U);

    /* Multi-century roundtrip: every valid day from 1582-10-15 through 2105-12-31. */
    prev_j = Q9K_DATE_GREGORIAN_START - 1U;
    for (y = 1582U; y <= 2105U; ++y) {
        for (m = 1U; m <= 12U; ++m) {
            uint32_t dim = q9k_date_days_in_month(y, m);
            for (d = 1U; d <= dim; ++d) {
                uint32_t j;
                uint32_t ry = 0U;
                uint32_t rm = 0U;
                uint32_t rd = 0U;

                if (y == 1582U && (m < 10U || (m == 10U && d < 15U)))
                    continue;
                j = q9k_date_to_julian(y, m, d);
                if (j != prev_j + 1U)
                    roundtrip_ok = 0;
                q9k_date_from_julian(j, &ry, &rm, &rd);
                if (ry != y || rm != m || rd != d)
                    roundtrip_ok = 0;
                prev_j = j;
            }
        }
    }
    CHECK(roundtrip_ok);

    /* Pre-Gregorian Julian date roundtrip. */
    q9k_date_from_julian(j_oct4, &y, &m, &d);
    CHECK(y == 1582U && m == 10U && d == 4U);
    /* Optional NULL output pointers must not crash. */
    q9k_date_from_julian(j_1970, &y, NULL, NULL);
    CHECK(y == 1970U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_packed_julian_gregor
 * Description:  Tests packed Q$Julian / Q$Gregor helpers and error handling.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_packed_julian_gregor(void)
{
    uint32_t packed_date = (2026U << 16) | (12U << 8) | 6U;
    uint32_t packed_time = (18U << 16) | (45U << 8) | 30U;
    uint32_t secs = 0U;
    uint32_t jul = 0U;
    uint32_t out_t = 0U;
    uint32_t out_d = 0U;

    CHECK(q9k_date_pack_julian(packed_time, packed_date, &secs, &jul) == Q9K_TRUE);
    CHECK(secs == 18U * 3600U + 45U * 60U + 30U);
    CHECK(jul == q9k_date_to_julian(2026U, 12U, 6U));

    CHECK(q9k_date_unpack_gregor(secs, jul, &out_t, &out_d) == Q9K_TRUE);
    CHECK(out_t == packed_time && out_d == packed_date);

    /* Error cases and 32-bit overflow / range boundaries. */
    CHECK(q9k_date_pack_julian(24U << 16, packed_date, &secs, &jul) == Q9K_FALSE);
    CHECK(q9k_date_pack_julian(packed_time, (2026U << 16) | (13U << 8) | 1U, &secs, &jul)
          == Q9K_FALSE);
    CHECK(q9k_date_pack_julian(packed_time, packed_date, NULL, &jul) == Q9K_FALSE);
    CHECK(q9k_date_unpack_gregor(Q9K_DATE_SECS_PER_DAY, jul, &out_t, &out_d) == Q9K_FALSE);
    CHECK(q9k_date_unpack_gregor(0U, 0U, &out_t, &out_d) == Q9K_FALSE);
    CHECK(q9k_date_unpack_gregor(0U, jul, NULL, &out_d) == Q9K_FALSE);

    /* Exact lower/upper representable bounds and overflow rejection. */
    {
        uint32_t ry = 99U;
        uint32_t rm = 99U;
        uint32_t rd = 99U;

        CHECK(q9k_date_to_julian(Q9K_DATE_MIN_YEAR, 1U, 1U) == Q9K_DATE_MIN_JULIAN);
        CHECK(q9k_date_from_julian(Q9K_DATE_MIN_JULIAN, &ry, &rm, &rd) == Q9K_TRUE);
        CHECK(ry == Q9K_DATE_MIN_YEAR && rm == 1U && rd == 1U);

        CHECK(q9k_date_to_julian(Q9K_DATE_MAX_YEAR, 12U, 31U) == Q9K_DATE_MAX_JULIAN);
        CHECK(q9k_date_from_julian(Q9K_DATE_MAX_JULIAN, &ry, &rm, &rd) == Q9K_TRUE);
        CHECK(ry == Q9K_DATE_MAX_YEAR && rm == 12U && rd == 31U);

        CHECK(q9k_date_is_valid(Q9K_DATE_MAX_YEAR, 12U, 31U) == Q9K_TRUE);
        CHECK(q9k_date_is_valid(Q9K_DATE_MAX_YEAR + 1U, 1U, 1U) == Q9K_FALSE);
        CHECK(q9k_date_to_julian(Q9K_DATE_MAX_YEAR + 1U, 1U, 1U) == 0U);
        CHECK(q9k_date_to_julian((uint32_t)0xFFFFFFFFUL, 12U, 31U) == 0U);

        CHECK(q9k_date_from_julian(0U, &ry, &rm, &rd) == Q9K_FALSE);
        CHECK(ry == 0U && rm == 0U && rd == 0U);
        CHECK(q9k_date_from_julian(Q9K_DATE_MIN_JULIAN - 1U, &ry, &rm, &rd) == Q9K_FALSE);
        CHECK(q9k_date_from_julian(Q9K_DATE_MAX_JULIAN + 1U, &ry, &rm, &rd) == Q9K_FALSE);
        CHECK(q9k_date_from_julian((uint32_t)0xFFFFFFFFUL, &ry, &rm, &rd) == Q9K_FALSE);

        /* Packed Q$Gregor 16-bit year ceiling (65535-12-31) and rejection above/below. */
        CHECK(q9k_date_to_julian(Q9K_DATE_PACKED_MAX_YEAR, 12U, 31U)
              == Q9K_DATE_PACKED_MAX_JULIAN);
        CHECK(q9k_date_unpack_gregor(0U, Q9K_DATE_PACKED_MAX_JULIAN, &out_t, &out_d) == Q9K_TRUE);
        CHECK(out_d == ((Q9K_DATE_PACKED_MAX_YEAR << 16) | (12U << 8) | 31U));
        CHECK(q9k_date_unpack_gregor(0U, Q9K_DATE_PACKED_MAX_JULIAN + 1U, &out_t, &out_d)
              == Q9K_FALSE);
        CHECK(q9k_date_unpack_gregor(0U, Q9K_DATE_MIN_JULIAN - 1U, &out_t, &out_d) == Q9K_FALSE);
        CHECK(q9k_date_unpack_gregor(0U, (uint32_t)0xFFFFFFFFUL, &out_t, &out_d) == Q9K_FALSE);

        /* Weekday stays overflow-free at UINT32_MAX. */
        CHECK(q9k_date_weekday((uint32_t)0xFFFFFFFFUL) < 7U);
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs every test group.
 * Parameter:    void                             no parameter
 * Return:       int                              0 if every check passed, else 1
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
    test_calendar_rules();
    test_julian_and_roundtrip();
    test_packed_julian_gregor();
    printf("kernel_common date (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
