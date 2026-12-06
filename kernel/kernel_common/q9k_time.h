/*-------------------------------------------------------------------------------------------------
 * File:         q9k_time.h
 *
 * Description:  Portable Q9-System interval and Q$Sleep tick decoding shared by the 68k, x86 and
 *               ARM64 kernels. Converts bit-31 fractional intervals (1/256 seconds) to system
 *               ticks using exact overflow-free 32-bit unsigned arithmetic with saturation (no
 *               64-bit types or 64-bit division). Supports external and header-only linkage.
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

#ifndef Q9K_TIME_H
#define Q9K_TIME_H

#include "q9k_base.h"

#define Q9K_TIME_FRAC_BIT   ((uint32_t)0x80000000U)  /* bit 31: value is in 1/256 seconds */
#define Q9K_TIME_FRAC_MASK  ((uint32_t)0x7FFFFFFFU)  /* low 31-bit magnitude */
#define Q9K_TIME_FRAC_UNIT  256U                     /* fractional units per second */
#define Q9K_TIME_MAX_TICKS  ((uint32_t)0xFFFFFFFFU)  /* saturation ceiling */

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_interval_to_ticks_floor
 * Description:  Converts a Q9-System interval to system ticks, truncating fractional ticks toward
 *               zero. If bit 31 is clear, returns interval unchanged. If bit 31 is set, converts
 *               (interval & 0x7FFFFFFF) 1/256-second units at rate hz ticks/s with saturation at
 *               Q9K_TIME_MAX_TICKS (returns 0 if hz == 0 or magnitude == 0).
 * Parameter:    uint32_t interval                caller interval (ticks or bit-31 1/256 s)
 *               uint32_t hz                      system clock ticks per second
 * Return:       uint32_t                         converted ticks (saturated at UINT32_MAX)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_time_interval_to_ticks_floor(uint32_t interval, uint32_t hz);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_interval_to_ticks_ceil
 * Description:  Converts a Q9-System interval to system ticks, rounding fractional ticks up. If
 *               bit 31 is clear, returns interval unchanged. If bit 31 is set, converts
 *               (interval & 0x7FFFFFFF) 1/256-second units at rate hz ticks/s with ceiling and
 *               saturation at Q9K_TIME_MAX_TICKS (returns 0 if hz == 0 or magnitude == 0).
 * Parameter:    uint32_t interval                caller interval (ticks or bit-31 1/256 s)
 *               uint32_t hz                      system clock ticks per second
 * Return:       uint32_t                         converted ticks (saturated at UINT32_MAX)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_time_interval_to_ticks_ceil(uint32_t interval, uint32_t hz);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_sleep_ticks
 * Description:  Decodes a Q$Sleep request into wait ticks (n - 1 semantics):
 *                 - request == 0 or 0x80000000 -> infinite sleep (returns Q9K_FALSE, *out_ticks=0)
 *                 - raw ticks: 1 -> yield (0 wait ticks), n > 1 -> n - 1 wait ticks
 *                 - fractional (bit 31 set, magnitude > 0): floor((mag * hz) / 256), clamped to
 *                   [1 .. UINT32_MAX], then minus 1 -> *out_ticks in [0 .. UINT32_MAX - 1].
 * Parameter:    uint32_t request                 Q$Sleep request (ticks or bit-31 1/256 s)
 *               uint32_t hz                      system clock ticks per second
 *               uint32_t *out_ticks              optional: receives wait ticks (0 if infinite)
 * Return:       int                              Q9K_TRUE if finite sleep, Q9K_FALSE if infinite
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_sleep_ticks(uint32_t request, uint32_t hz, uint32_t *out_ticks);

#ifdef Q9K_HEADER_ONLY
#include "q9k_time.c"
#endif

#endif /* Q9K_TIME_H */
