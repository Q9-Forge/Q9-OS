//-------------------------------------------------------------------------------------------------
// File:         date_x86.c
//
// Description:  Standalone Q9/x86 "date" command: queries Q$Time and prints UTC date/time
//               (YYYY-MM-DD HH:MM:SS), optionally with tick counter (-t).
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 3)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"

#pragma GCC visibility push(hidden)

static int is_leap(uint32_t y)
{
    return ((y % 4U) == 0U && ((y % 100U) != 0U || (y % 400U) == 0U));
}

static uint32_t month_days(uint32_t y, uint32_t m)
{
    if (m == 2U)
        return is_leap(y) ? 29U : 28U;
    if (m == 4U || m == 6U || m == 9U || m == 11U)
        return 30U;
    return 31U;
}

static void put2(uint32_t v)
{
    char d[2];
    d[0] = (char)('0' + ((v / 10U) % 10U));
    d[1] = (char)('0' + (v % 10U));
    (void)q9_write(Q9_PATH_STDOUT, d, 2U);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    uint32_t secs = 0U;
    uint32_t ticks = 0U;
    uint32_t days;
    uint32_t rem;
    uint32_t year = 1970U;
    uint32_t month = 1U;
    uint32_t hour;
    uint32_t min;
    uint32_t sec;
    int show_ticks = 0;
    int32_t rc;

    (void)state;
    if (fp != 0 && fp->params != 0 && fp->param_size >= 2U) {
        uint32_t i;
        for (i = 0U; i + 1U < fp->param_size && fp->params[i] != '\0'; ++i) {
            if (fp->params[i] == '-' && (fp->params[i + 1U] == 't' || fp->params[i + 1U] == 'T'))
                show_ticks = 1;
        }
    }

    rc = q9_time(&secs, &ticks);
    if (rc < 0) {
        q9_puts(Q9_PATH_STDERR, "date: Q$Time error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
        q9_putln(Q9_PATH_STDERR, "");
        return 1;
    }

    days = secs / 86400U;
    rem = secs % 86400U;
    hour = rem / 3600U;
    rem %= 3600U;
    min = rem / 60U;
    sec = rem % 60U;

    for (;;) {
        uint32_t yd = is_leap(year) ? 366U : 365U;
        if (days < yd)
            break;
        days -= yd;
        ++year;
    }
    for (;;) {
        uint32_t md = month_days(year, month);
        if (days < md)
            break;
        days -= md;
        ++month;
    }

    q9_putu32(Q9_PATH_STDOUT, year);
    q9_puts(Q9_PATH_STDOUT, "-");
    put2(month);
    q9_puts(Q9_PATH_STDOUT, "-");
    put2(days + 1U);
    q9_puts(Q9_PATH_STDOUT, " ");
    put2(hour);
    q9_puts(Q9_PATH_STDOUT, ":");
    put2(min);
    q9_puts(Q9_PATH_STDOUT, ":");
    put2(sec);
    if (show_ticks) {
        q9_puts(Q9_PATH_STDOUT, " (ticks ");
        q9_putu32(Q9_PATH_STDOUT, ticks & 0xFFFFU);
        q9_puts(Q9_PATH_STDOUT, "/");
        q9_putu32(Q9_PATH_STDOUT, ticks >> 16);
        q9_puts(Q9_PATH_STDOUT, ")");
    }
    q9_putln(Q9_PATH_STDOUT, "");
    return 0;
}

#pragma GCC visibility pop
