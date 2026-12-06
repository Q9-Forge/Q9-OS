/*-------------------------------------------------------------------------------------------------
 * File:         q9k_alarm.c
 *
 * Description:  Implementation of Q9-System alarm countdown, wrap-safe deadline comparison and
 *               absolute time-to-ticks arithmetic (see q9k_alarm.h). Pure 32-bit C89/C11.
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
 * 26-12-06| 0.11| Use pure unsigned bit-31 check in q9k_alarm_deadline_due                 | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_HEADER_ONLY
#include "q9k_alarm.h"
#endif

Q9K_API int q9k_alarm_deadline_due(uint32_t due, uint32_t now)
{
    uint32_t diff = (uint32_t)(due - now);

    return (diff == 0U || (diff & (uint32_t)0x80000000U) != 0U) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_alarm_abs_due(uint32_t target_day, uint32_t target_sec,
                              uint32_t now_day, uint32_t now_sec)
{
    if (now_day < target_day) {
        return Q9K_FALSE;
    }
    if (now_day == target_day && now_sec < target_sec) {
        return Q9K_FALSE;
    }
    return Q9K_TRUE;
}

Q9K_API int q9k_alarm_tick_step(uint32_t *remaining, uint32_t cycle_ticks, int *out_active)
{
    if (remaining == NULL || *remaining == 0U) {
        if (out_active != NULL) {
            *out_active = Q9K_FALSE;
        }
        return Q9K_FALSE;
    }
    if (*remaining > 1U) {
        --(*remaining);
        if (out_active != NULL) {
            *out_active = Q9K_TRUE;
        }
        return Q9K_FALSE;
    }
    if (cycle_ticks != 0U) {
        *remaining = cycle_ticks;
        if (out_active != NULL) {
            *out_active = Q9K_TRUE;
        }
    } else {
        *remaining = 0U;
        if (out_active != NULL) {
            *out_active = Q9K_FALSE;
        }
    }
    return Q9K_TRUE;
}

Q9K_API int q9k_alarm_abs_to_ticks(uint32_t target_day, uint32_t target_sec,
                                   uint32_t now_day, uint32_t now_sec,
                                   uint32_t hz, uint32_t *out_ticks)
{
    uint32_t days_diff;
    uint32_t sec_diff;
    uint32_t total_secs;
    uint32_t ticks;

    if (target_sec >= Q9K_DATE_SECS_PER_DAY || now_sec >= Q9K_DATE_SECS_PER_DAY) {
        if (out_ticks != NULL) {
            *out_ticks = 0U;
        }
        return Q9K_FALSE;
    }

    if (q9k_alarm_abs_due(target_day, target_sec, now_day, now_sec)) {
        if (out_ticks != NULL) {
            *out_ticks = 0U;
        }
        return Q9K_TRUE;
    }

    if (target_sec >= now_sec) {
        days_diff = target_day - now_day;
        sec_diff = target_sec - now_sec;
    } else {
        days_diff = (target_day - now_day) - 1U;
        sec_diff = (Q9K_DATE_SECS_PER_DAY - now_sec) + target_sec;
    }

    if (hz == 0U) {
        if (out_ticks != NULL) {
            *out_ticks = 0U;
        }
        return Q9K_TRUE;
    }

    /* Convert days_diff * 86400 + sec_diff -> total_secs with 32-bit saturation. */
    if (days_diff > (Q9K_TIME_MAX_TICKS / Q9K_DATE_SECS_PER_DAY)) {
        ticks = Q9K_TIME_MAX_TICKS;
    } else {
        uint32_t day_secs = days_diff * Q9K_DATE_SECS_PER_DAY;
        if (sec_diff > Q9K_TIME_MAX_TICKS - day_secs) {
            ticks = Q9K_TIME_MAX_TICKS;
        } else {
            total_secs = day_secs + sec_diff;
            if (total_secs > Q9K_TIME_MAX_TICKS / hz) {
                ticks = Q9K_TIME_MAX_TICKS;
            } else {
                ticks = total_secs * hz;
            }
        }
    }

    if (out_ticks != NULL) {
        *out_ticks = ticks;
    }
    return Q9K_TRUE;
}
