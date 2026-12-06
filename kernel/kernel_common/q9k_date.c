/*-------------------------------------------------------------------------------------------------
 * File:         q9k_date.c
 *
 * Description:  Calendar and Julian day arithmetic implementation (see q9k_date.h). Compiled once
 *               per program, or pulled in by the header in header-only mode (Q9K_HEADER_ONLY).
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
 * 26-12-06| 0.11| Guard 32-bit arithmetic against year and Julian day overflows            | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include "q9k_date.h"

#ifndef Q9K_DATE_C
#define Q9K_DATE_C

#define Q9K_DATE_GREG_YEAR  1582U
#define Q9K_DATE_GREG_MONTH 10U
#define Q9K_DATE_GREG_DAY   15U

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_is_gregorian
 * Description:  Reports whether a calendar date falls on or after 15 Oct 1582.
 * Parameter:    uint32_t year, month, day        calendar date
 * Return:       int                              Q9K_TRUE if Gregorian, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_date_is_gregorian(uint32_t year, uint32_t month, uint32_t day)
{
    if (year != Q9K_DATE_GREG_YEAR)
        return (year > Q9K_DATE_GREG_YEAR) ? Q9K_TRUE : Q9K_FALSE;
    if (month != Q9K_DATE_GREG_MONTH)
        return (month > Q9K_DATE_GREG_MONTH) ? Q9K_TRUE : Q9K_FALSE;
    return (day >= Q9K_DATE_GREG_DAY) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_is_leap_year
 * Description:  Reports whether year is a leap year (Gregorian rule from 1582 onward, Julian
 *               rule before 1582).
 * Parameter:    uint32_t year                    calendar year
 * Return:       int                              Q9K_TRUE if leap year, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_date_is_leap_year(uint32_t year)
{
    if (year < Q9K_DATE_GREG_YEAR)
        return ((year % 4U) == 0U) ? Q9K_TRUE : Q9K_FALSE;
    if ((year % 400U) == 0U)
        return Q9K_TRUE;
    if ((year % 100U) == 0U)
        return Q9K_FALSE;
    return ((year % 4U) == 0U) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_days_in_month
 * Description:  Returns the number of days in the given month and year (0 if month invalid).
 * Parameter:    uint32_t year                    calendar year
 *               uint32_t month                   month (1..12)
 * Return:       uint32_t                         days in month (28..31), or 0 on invalid month
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_date_days_in_month(uint32_t year, uint32_t month)
{
    static const uint8_t days[12] = {
        31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U
    };

    if (month < 1U || month > 12U)
        return 0U;
    if (month == 2U && q9k_date_is_leap_year(year))
        return 29U;
    return (uint32_t)days[month - 1U];
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_is_valid
 * Description:  Strictly validates a calendar date, including leap years and the October 1582
 *               Gregorian transition gap (5..14 Oct 1582 do not exist).
 * Parameter:    uint32_t year, month, day        calendar date
 * Return:       int                              Q9K_TRUE if valid, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_date_is_valid(uint32_t year, uint32_t month, uint32_t day)
{
    uint32_t max_day;

    if (year > Q9K_DATE_MAX_YEAR)
        return Q9K_FALSE;
    max_day = q9k_date_days_in_month(year, month);
    if (max_day == 0U || day < 1U || day > max_day)
        return Q9K_FALSE;
    if (year == Q9K_DATE_GREG_YEAR && month == Q9K_DATE_GREG_MONTH &&
        day >= 5U && day <= 14U)
        return Q9K_FALSE;
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_is_valid
 * Description:  Validates an hour/minute/second triple.
 * Parameter:    uint32_t hour, minute, second    time fields
 * Return:       int                              Q9K_TRUE if valid, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_time_is_valid(uint32_t hour, uint32_t minute, uint32_t second)
{
    return (hour <= 23U && minute <= 59U && second <= 59U) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_to_julian
 * Description:  Converts a calendar date to the Q9 midnight-based Julian day number (astronomical
 *               JDN - 1; 1 Jan 1970 = 2440587). Accepts day 1..31 like Q$Julian.
 * Parameter:    uint32_t year, month, day        calendar date
 * Return:       uint32_t                         Q9 day number, or 0 if month/day out of range
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_date_to_julian(uint32_t year, uint32_t month, uint32_t day)
{
    uint32_t a;
    uint32_t y;
    uint32_t m;

    if (year > Q9K_DATE_MAX_YEAR || month < 1U || month > 12U || day < 1U || day > 31U)
        return 0U;

    a = (14U - month) / 12U;
    y = year + 4800U - a;
    m = month + 12U * a - 3U;

    if (q9k_date_is_gregorian(year, month, day)) {
        return day + (153U * m + 2U) / 5U + 365U * y
             + y / 4U - y / 100U + y / 400U - 32045U - 1U;
    }
    return day + (153U * m + 2U) / 5U + 365U * y
         + y / 4U - 32083U - 1U;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_from_julian
 * Description:  Converts a Q9 midnight-based Julian day number back to a calendar date.
 *               Rejects values outside [Q9K_DATE_MIN_JULIAN .. Q9K_DATE_MAX_JULIAN] to avoid
 *               32-bit unsigned overflow or year underflow.
 * Parameter:    uint32_t julian                  Q9 day number
 *               uint32_t *out_year               optional: receives year (0 on error)
 *               uint32_t *out_month              optional: receives month 1..12 (0 on error)
 *               uint32_t *out_day                optional: receives day 1..31 (0 on error)
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE if out of range
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_date_from_julian(uint32_t julian, uint32_t *out_year,
                                 uint32_t *out_month, uint32_t *out_day)
{
    uint32_t l;
    uint32_t n;
    uint32_t i;
    uint32_t j;
    uint32_t k;
    uint32_t year;
    uint32_t month;
    uint32_t day;

    if (julian < Q9K_DATE_MIN_JULIAN || julian > Q9K_DATE_MAX_JULIAN) {
        if (out_year != NULL)
            *out_year = 0U;
        if (out_month != NULL)
            *out_month = 0U;
        if (out_day != NULL)
            *out_day = 0U;
        return Q9K_FALSE;
    }

    julian += 1U;   /* convert to astronomical JDN */

    if (julian >= Q9K_DATE_GREGORIAN_START + 1U) {
        l = julian + 68569U;
        n = (4U * l) / 146097U;
        l = l - (146097U * n + 3U) / 4U;
        i = (4000U * (l + 1U)) / 1461001U;
        l = l - (1461U * i) / 4U + 31U;
        j = (80U * l) / 2447U;
        day = l - (2447U * j) / 80U;
        l = j / 11U;
        month = j + 2U - 12U * l;
        year = 100U * (n - 49U) + i + l;
    } else {
        j = julian + 1402U;
        k = (j - 1U) / 1461U;
        l = j - 1461U * k;
        n = (l - 1U) / 365U - l / 1461U;
        i = l - 365U * n + 30U;
        j = (80U * i) / 2447U;
        day = i - (2447U * j) / 80U;
        i = j / 11U;
        month = j + 2U - 12U * i;
        year = 4U * k + n + i - 4716U;
    }

    if (out_year != NULL)
        *out_year = year;
    if (out_month != NULL)
        *out_month = month;
    if (out_day != NULL)
        *out_day = day;
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_weekday
 * Description:  Computes the day of the week from a Q9 midnight-based Julian day number without
 *               32-bit addition overflow.
 * Parameter:    uint32_t julian                  Q9 day number
 * Return:       uint32_t                         weekday: 0 = Sunday .. 6 = Saturday
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_date_weekday(uint32_t julian)
{
    return ((julian % 7U) + 2U) % 7U;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_to_seconds
 * Description:  Converts packed Q9 time (00hhmmss) to seconds since midnight.
 * Parameter:    uint32_t packed_time             00hhmmss
 *               uint32_t *out_seconds            receives seconds (0..86399)
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE on invalid time
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_time_to_seconds(uint32_t packed_time, uint32_t *out_seconds)
{
    uint32_t hour = (packed_time >> 16) & 0xFFU;
    uint32_t min = (packed_time >> 8) & 0xFFU;
    uint32_t sec = packed_time & 0xFFU;

    if (out_seconds == NULL || !q9k_time_is_valid(hour, min, sec))
        return Q9K_FALSE;
    *out_seconds = hour * 3600U + min * 60U + sec;
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_time_from_seconds
 * Description:  Converts seconds since midnight (0..86399) to packed Q9 time (00hhmmss).
 * Parameter:    uint32_t seconds                 seconds since midnight
 *               uint32_t *out_packed_time        receives 00hhmmss
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE if out of range
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_time_from_seconds(uint32_t seconds, uint32_t *out_packed_time)
{
    if (out_packed_time == NULL || seconds >= Q9K_DATE_SECS_PER_DAY)
        return Q9K_FALSE;
    *out_packed_time = ((seconds / 3600U) << 16)
                     | (((seconds / 60U) % 60U) << 8)
                     | (seconds % 60U);
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_pack_julian
 * Description:  Q$Julian core: converts packed time (00hhmmss) and date (yyyymmdd) to seconds
 *               since midnight and Q9 day number.
 * Parameter:    uint32_t packed_time             00hhmmss
 *               uint32_t packed_date             yyyymmdd
 *               uint32_t *out_seconds            receives seconds since midnight
 *               uint32_t *out_julian             receives Q9 day number
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE on invalid input
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_date_pack_julian(uint32_t packed_time, uint32_t packed_date,
                                 uint32_t *out_seconds, uint32_t *out_julian)
{
    uint32_t year = (packed_date >> 16) & 0xFFFFU;
    uint32_t month = (packed_date >> 8) & 0xFFU;
    uint32_t day = packed_date & 0xFFU;
    uint32_t seconds;
    uint32_t julian;

    if (out_seconds == NULL || out_julian == NULL)
        return Q9K_FALSE;
    if (!q9k_time_to_seconds(packed_time, &seconds))
        return Q9K_FALSE;
    julian = q9k_date_to_julian(year, month, day);
    if (julian == 0U)
        return Q9K_FALSE;
    *out_seconds = seconds;
    *out_julian = julian;
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_date_unpack_gregor
 * Description:  Q$Gregor core: converts seconds since midnight and Q9 day number to packed time
 *               (00hhmmss) and packed date (yyyymmdd).
 * Parameter:    uint32_t seconds                 seconds since midnight
 *               uint32_t julian                  Q9 day number (> 0)
 *               uint32_t *out_packed_time        receives 00hhmmss
 *               uint32_t *out_packed_date        receives yyyymmdd
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE on invalid input
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_date_unpack_gregor(uint32_t seconds, uint32_t julian,
                                   uint32_t *out_packed_time, uint32_t *out_packed_date)
{
    uint32_t year;
    uint32_t month;
    uint32_t day;
    uint32_t packed_time;

    if (out_packed_time == NULL || out_packed_date == NULL)
        return Q9K_FALSE;
    if (julian < Q9K_DATE_MIN_JULIAN || julian > Q9K_DATE_PACKED_MAX_JULIAN)
        return Q9K_FALSE;
    if (!q9k_time_from_seconds(seconds, &packed_time))
        return Q9K_FALSE;
    if (!q9k_date_from_julian(julian, &year, &month, &day) || year > Q9K_DATE_PACKED_MAX_YEAR)
        return Q9K_FALSE;
    *out_packed_time = packed_time;
    *out_packed_date = (year << 16) | (month << 8) | day;
    return Q9K_TRUE;
}

#endif /* Q9K_DATE_C */
