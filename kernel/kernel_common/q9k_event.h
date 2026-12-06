/*-------------------------------------------------------------------------------------------------
 * File:         q9k_event.h
 *
 * Description:  Portable Q9-System event value, range and name helpers (Q$Event), shared by the
 *               68k and x86 kernels (and ready for ARM64). Provides overflow-free signed 32-bit
 *               saturating addition, inclusive signed range checks, 16-bit increment sign
 *               extension and event name character/matching helpers. Plain C89/C11, supports
 *               external and header-only linkage (see q9k_base.h).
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

#ifndef Q9K_EVENT_H
#define Q9K_EVENT_H

#include "q9k_base.h"

#define Q9K_EVENT_INT32_MAX ((int32_t)0x7FFFFFFF)
#define Q9K_EVENT_INT32_MIN ((int32_t)(-Q9K_EVENT_INT32_MAX - 1))

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_sign_extend16
 * Description:  Sign-extends a 16-bit two's-complement event increment (wait_inc / signal_inc)
 *               to int32_t without implementation-defined signed conversions.
 * Parameter:    uint16_t raw                     16-bit raw increment
 * Return:       int32_t                          signed value in [-32768 .. 32767]
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int32_t q9k_event_sign_extend16(uint16_t raw);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_add_sat
 * Description:  Signed 32-bit saturating addition clamped to [Q9K_EVENT_INT32_MIN ..
 *               Q9K_EVENT_INT32_MAX] with zero signed-overflow undefined behavior.
 * Parameter:    int32_t value                    current event value
 *               int32_t delta                    increment (positive, negative or zero)
 * Return:       int32_t                          clamped sum
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int32_t q9k_event_add_sat(int32_t value, int32_t delta);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_in_range
 * Description:  Checks whether signed 32-bit value lies inside [min_val .. max_val] (inclusive).
 *               Returns Q9K_FALSE when min_val > max_val (empty range).
 * Parameter:    int32_t value                    current event value
 *               int32_t min_val                  inclusive lower bound
 *               int32_t max_val                  inclusive upper bound
 * Return:       int                              Q9K_TRUE if in range, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_event_in_range(int32_t value, int32_t min_val, int32_t max_val);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_is_name_char
 * Description:  Reports whether a byte is a valid printable non-space ASCII event name character
 *               (0x21..0x7E, classic 68k Q$Event convention).
 * Parameter:    uint8_t c                        character byte
 * Return:       int                              Q9K_TRUE if valid name char, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_event_is_name_char(uint8_t c);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_name_len
 * Description:  Measures a non-NUL-terminated classic Q$Event name ending at the first non-name
 *               character. Returns 0 if name is NULL, empty, or exceeds max_len characters.
 * Parameter:    const uint8_t *name              caller name buffer
 *               size_t max_len                   maximum permitted name length
 * Return:       size_t                           name length (1..max_len) or 0 if invalid
 *-------------------------------------------------------------------------------------------------*/
Q9K_API size_t q9k_event_name_len(const uint8_t *name, size_t max_len);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_name_eq_cs
 * Description:  Case-sensitive comparison of a NUL-padded stored event name (up to max_len bytes)
 *               against a caller name terminated by the first non-name character (68k Q$Event).
 * Parameter:    const uint8_t *stored            stored NUL-padded name
 *               const uint8_t *caller            caller name buffer
 *               size_t max_len                   maximum name length
 * Return:       int                              Q9K_TRUE if equal, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_event_name_eq_cs(const uint8_t *stored, const uint8_t *caller, size_t max_len);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_event_name_eq_ci
 * Description:  ASCII case-insensitive comparison of two NUL-terminated event names (x86
 *               Q$Event convention). Returns Q9K_FALSE if either pointer is NULL.
 * Parameter:    const char *left                 first NUL-terminated name
 *               const char *right                second NUL-terminated name
 * Return:       int                              Q9K_TRUE if equal, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_event_name_eq_ci(const char *left, const char *right);

#ifdef Q9K_HEADER_ONLY
#include "q9k_event.c"
#endif

#endif /* Q9K_EVENT_H */
