/*-------------------------------------------------------------------------------------------------
 * File:         q9k_alarm.h
 *
 * Description:  Portable Q9-System alarm countdown, wrap-safe deadline comparison and absolute
 *               time-to-ticks arithmetic (Q$Alarm), shared by the 68k and x86 kernels (and ready
 *               for ARM64). Pure 32-bit unsigned/signed arithmetic without 64-bit division.
 *               Plain C89/C11, supports external and header-only linkage (see q9k_base.h).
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

#ifndef Q9K_ALARM_H
#define Q9K_ALARM_H

#include "q9k_base.h"
#include "q9k_date.h"
#include "q9k_time.h"

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_alarm_deadline_due
 * Description:  Wrap-safe 32-bit tick/deadline comparison: returns Q9K_TRUE when now has reached
 *               or passed due (pure unsigned modular check: diff == 0 or bit 31 of diff set).
 * Parameter:    uint32_t due                     target tick/deadline
 *               uint32_t now                     current tick counter
 * Return:       int                              Q9K_TRUE if due, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_alarm_deadline_due(uint32_t due, uint32_t now);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_alarm_abs_due
 * Description:  Checks whether an absolute alarm (target_day, target_sec) has been reached or
 *               passed by (now_day, now_sec).
 * Parameter:    uint32_t target_day              target Q9 Julian day number
 *               uint32_t target_sec              target second of day (0..86399)
 *               uint32_t now_day                 current Q9 Julian day number
 *               uint32_t now_sec                 current second of day (0..86399)
 * Return:       int                              Q9K_TRUE if due, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_alarm_abs_due(uint32_t target_day, uint32_t target_sec,
                              uint32_t now_day, uint32_t now_sec);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_alarm_tick_step
 * Description:  Advances a relative countdown alarm by one tick.
 *                 - If *remaining > 1: decrements *remaining, *out_active = Q9K_TRUE, returns
 *                   Q9K_FALSE (not yet fired).
 *                 - If *remaining == 1: fires! Reloads *remaining = cycle_ticks (if non-zero,
 *                   *out_active = Q9K_TRUE) or clears *remaining = 0 (*out_active = Q9K_FALSE),
 *                   returns Q9K_TRUE.
 *                 - If remaining == NULL or *remaining == 0: *out_active = Q9K_FALSE, returns
 *                   Q9K_FALSE.
 * Parameter:    uint32_t *remaining              remaining ticks (updated in place)
 *               uint32_t cycle_ticks             reload interval for cyclic alarms (0 = one-shot)
 *               int *out_active                  optional: Q9K_TRUE if alarm stays armed
 * Return:       int                              Q9K_TRUE if the alarm fired on this tick
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_alarm_tick_step(uint32_t *remaining, uint32_t cycle_ticks, int *out_active);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_alarm_abs_to_ticks
 * Description:  Computes the number of system ticks from (now_day, now_sec) until
 *               (target_day, target_sec) at rate hz ticks/s, saturating at Q9K_TIME_MAX_TICKS on
 *               32-bit overflow. If target <= now, sets *out_ticks = 0 and returns Q9K_TRUE.
 *               Returns Q9K_FALSE if target_sec or now_sec >= Q9K_DATE_SECS_PER_DAY.
 * Parameter:    uint32_t target_day              target Julian day
 *               uint32_t target_sec              target second of day (0..86399)
 *               uint32_t now_day                 current Julian day
 *               uint32_t now_sec                 current second of day (0..86399)
 *               uint32_t hz                      ticks per second
 *               uint32_t *out_ticks              optional: receives ticks until due
 * Return:       int                              Q9K_TRUE on valid inputs, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_alarm_abs_to_ticks(uint32_t target_day, uint32_t target_sec,
                                   uint32_t now_day, uint32_t now_sec,
                                   uint32_t hz, uint32_t *out_ticks);

#ifdef Q9K_HEADER_ONLY
#include "q9k_alarm.c"
#endif

#endif /* Q9K_ALARM_H */
