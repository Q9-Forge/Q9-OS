/*-------------------------------------------------------------------------------------------------
 * File:         q9k_date.h
 *
 * Description:  Portable Q9-System calendar and Julian day arithmetic (Q$Julian / Q$Gregor):
 *               leap year and month-length queries, date validation, calendar date <-> midnight-
 *               based Julian day number (1 Jan 1970 = 2440587), weekday (0 = Sunday) and packed
 *               time/date conversion (00hhmmss, yyyymmdd).
 *
 *               The Gregorian calendar begins on 15 Oct 1582 (Q9 day number 2299160); earlier
 *               dates follow the Julian leap-year rule. Supports both external and header-only
 *               linkage (see q9k_base.h).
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

#ifndef Q9K_DATE_H
#define Q9K_DATE_H

#include "q9k_base.h"

#define Q9K_DATE_GREGORIAN_START 2299160U  /* 15 Oct 1582 as Q9 midnight day number */
#define Q9K_DATE_EPOCH_1970      2440587U  /* 1 Jan 1970 as Q9 midnight day number */
#define Q9K_DATE_SECS_PER_DAY    86400U    /* 24 * 3600 seconds */

/* Calendar rules and validation. */
Q9K_API int q9k_date_is_gregorian(uint32_t year, uint32_t month, uint32_t day);
Q9K_API int q9k_date_is_leap_year(uint32_t year);
Q9K_API uint32_t q9k_date_days_in_month(uint32_t year, uint32_t month);
Q9K_API int q9k_date_is_valid(uint32_t year, uint32_t month, uint32_t day);
Q9K_API int q9k_time_is_valid(uint32_t hour, uint32_t minute, uint32_t second);

/* Julian day number conversion and weekday (0 = Sunday .. 6 = Saturday). */
Q9K_API uint32_t q9k_date_to_julian(uint32_t year, uint32_t month, uint32_t day);
Q9K_API void q9k_date_from_julian(uint32_t julian, uint32_t *out_year,
                                  uint32_t *out_month, uint32_t *out_day);
Q9K_API uint32_t q9k_date_weekday(uint32_t julian);

/* Packed Q9 time (00hhmmss) and Q$Julian / Q$Gregor helpers. */
Q9K_API int q9k_time_to_seconds(uint32_t packed_time, uint32_t *out_seconds);
Q9K_API int q9k_time_from_seconds(uint32_t seconds, uint32_t *out_packed_time);
Q9K_API int q9k_date_pack_julian(uint32_t packed_time, uint32_t packed_date,
                                 uint32_t *out_seconds, uint32_t *out_julian);
Q9K_API int q9k_date_unpack_gregor(uint32_t seconds, uint32_t julian,
                                   uint32_t *out_packed_time, uint32_t *out_packed_date);

#ifdef Q9K_HEADER_ONLY
#include "q9k_date.c"
#endif

#endif /* Q9K_DATE_H */
