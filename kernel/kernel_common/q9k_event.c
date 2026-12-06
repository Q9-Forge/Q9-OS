/*-------------------------------------------------------------------------------------------------
 * File:         q9k_event.c
 *
 * Description:  Implementation of Q9-System event value, range and name helpers (see q9k_event.h).
 *               Plain C89/C11, zero signed-overflow UB, no 64-bit types required.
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
#include "q9k_event.h"
#endif

Q9K_PRIVATE uint8_t q9k_event_fold_ascii(uint8_t c)
{
    if (c >= (uint8_t)'a' && c <= (uint8_t)'z') {
        return (uint8_t)(c - (uint8_t)'a' + (uint8_t)'A');
    }
    return c;
}

Q9K_API int32_t q9k_event_sign_extend16(uint16_t raw)
{
    if ((raw & 0x8000U) != 0U) {
        return (int32_t)(raw & 0x7FFFU) - 32768;
    }
    return (int32_t)raw;
}

Q9K_API int32_t q9k_event_add_sat(int32_t value, int32_t delta)
{
    if (delta > 0) {
        if (value > Q9K_EVENT_INT32_MAX - delta) {
            return Q9K_EVENT_INT32_MAX;
        }
    } else if (delta < 0) {
        if (value < Q9K_EVENT_INT32_MIN - delta) {
            return Q9K_EVENT_INT32_MIN;
        }
    }
    return value + delta;
}

Q9K_API int q9k_event_in_range(int32_t value, int32_t min_val, int32_t max_val)
{
    return (value >= min_val && value <= max_val) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_event_is_name_char(uint8_t c)
{
    return (c > 0x20U && c < 0x7FU) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API size_t q9k_event_name_len(const uint8_t *name, size_t max_len)
{
    size_t i;

    if (name == NULL || max_len == 0U) {
        return 0U;
    }
    for (i = 0U; i <= max_len; ++i) {
        if (!q9k_event_is_name_char(name[i])) {
            break;
        }
    }
    return (i == 0U || i > max_len) ? 0U : i;
}

Q9K_API int q9k_event_name_eq_cs(const uint8_t *stored, const uint8_t *caller, size_t max_len)
{
    size_t i;

    if (stored == NULL || caller == NULL) {
        return Q9K_FALSE;
    }
    for (i = 0U; i < max_len; ++i) {
        uint8_t want = stored[i];
        uint8_t have = caller[i];

        if (want == 0U) {
            return q9k_event_is_name_char(have) ? Q9K_FALSE : Q9K_TRUE;
        }
        if (!q9k_event_is_name_char(have) || have != want) {
            return Q9K_FALSE;
        }
    }
    return Q9K_TRUE;
}

Q9K_API int q9k_event_name_eq_ci(const char *left, const char *right)
{
    size_t i = 0U;

    if (left == NULL || right == NULL) {
        return Q9K_FALSE;
    }
    while (left[i] != '\0' && right[i] != '\0') {
        if (q9k_event_fold_ascii((uint8_t)left[i]) != q9k_event_fold_ascii((uint8_t)right[i])) {
            return Q9K_FALSE;
        }
        ++i;
    }
    return (left[i] == '\0' && right[i] == '\0') ? Q9K_TRUE : Q9K_FALSE;
}
