/*-------------------------------------------------------------------------------------------------
 * File:         q9k_time.c
 *
 * Description:  Implementation of Q9-System interval and Q$Sleep tick decoding (see q9k_time.h).
 *               Pure 32-bit unsigned arithmetic with exact overflow detection and saturation;
 *               compiles cleanly in C89 and C11 (external or Q9K_HEADER_ONLY).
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

#ifndef Q9K_HEADER_ONLY
#include "q9k_time.h"
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_add_sat
 * Description:  Adds two uint32_t values, saturating at Q9K_TIME_MAX_TICKS on overflow.
 * Parameter:    uint32_t a, b                    addends
 * Return:       uint32_t                         saturated sum
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE uint32_t q9k_time_add_sat(uint32_t a, uint32_t b)
{
    if (b > Q9K_TIME_MAX_TICKS - a) {
        return Q9K_TIME_MAX_TICKS;
    }
    return a + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_frac_to_ticks
 * Description:  Computes floor((magnitude * hz) / 256) or ceil((magnitude * hz) / 256) in pure
 *               32-bit unsigned arithmetic by splitting both factors at 256 (8 bits), saturating
 *               at Q9K_TIME_MAX_TICKS on overflow.
 * Parameter:    uint32_t magnitude               31-bit count of 1/256-second units
 *               uint32_t hz                      ticks per second
 *               int round_up                     non-zero to round fractional ticks up (ceil)
 * Return:       uint32_t                         ticks (saturated at Q9K_TIME_MAX_TICKS)
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE uint32_t q9k_time_frac_to_ticks(uint32_t magnitude, uint32_t hz, int round_up)
{
    uint32_t n_hi;
    uint32_t n_lo;
    uint32_t hz_hi;
    uint32_t hz_lo;
    uint32_t prod_lo;
    uint32_t total;

    if (magnitude == 0U || hz == 0U) {
        return 0U;
    }

    n_hi = magnitude >> 8;
    n_lo = magnitude & 0xFFU;
    hz_hi = hz >> 8;
    hz_lo = hz & 0xFFU;

    /* (n_hi * hz_hi) * 256: check before multiplying so neither product nor shift overflows. */
    if (n_hi != 0U && hz_hi > (Q9K_TIME_MAX_TICKS >> 8) / n_hi) {
        return Q9K_TIME_MAX_TICKS;
    }
    total = (n_hi * hz_hi) << 8;

    /* n_hi <= 0x7FFFFF and hz_lo <= 0xFF -> product fits in uint32_t. */
    total = q9k_time_add_sat(total, n_hi * hz_lo);

    /* n_lo <= 0xFF and hz_hi <= 0xFFFFFF -> product fits in uint32_t. */
    total = q9k_time_add_sat(total, n_lo * hz_hi);

    /* n_lo <= 0xFF and hz_lo <= 0xFF -> product <= 65025. */
    prod_lo = n_lo * hz_lo;
    total = q9k_time_add_sat(total, prod_lo >> 8);

    if (round_up && ((prod_lo & 0xFFU) != 0U)) {
        total = q9k_time_add_sat(total, 1U);
    }
    return total;
}

Q9K_API uint32_t q9k_time_interval_to_ticks_floor(uint32_t interval, uint32_t hz)
{
    if ((interval & Q9K_TIME_FRAC_BIT) == 0U) {
        return interval;
    }
    return q9k_time_frac_to_ticks(interval & Q9K_TIME_FRAC_MASK, hz, 0);
}

Q9K_API uint32_t q9k_time_interval_to_ticks_ceil(uint32_t interval, uint32_t hz)
{
    if ((interval & Q9K_TIME_FRAC_BIT) == 0U) {
        return interval;
    }
    return q9k_time_frac_to_ticks(interval & Q9K_TIME_FRAC_MASK, hz, 1);
}

Q9K_API int q9k_sleep_ticks(uint32_t request, uint32_t hz, uint32_t *out_ticks)
{
    uint32_t count;

    if (request == 0U || request == Q9K_TIME_FRAC_BIT) {
        if (out_ticks != NULL) {
            *out_ticks = 0U;
        }
        return Q9K_FALSE;
    }

    if ((request & Q9K_TIME_FRAC_BIT) != 0U) {
        count = q9k_time_frac_to_ticks(request & Q9K_TIME_FRAC_MASK, hz, 0);
        if (count == 0U) {
            count = 1U;
        }
    } else {
        count = request;
    }

    if (out_ticks != NULL) {
        *out_ticks = count - 1U;
    }
    return Q9K_TRUE;
}
