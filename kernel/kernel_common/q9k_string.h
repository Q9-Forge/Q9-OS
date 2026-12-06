/*-------------------------------------------------------------------------------------------------
 * File:         q9k_string.h
 *
 * Description:  Freestanding memory/string primitives and Q9-System module name comparisons
 *               shared by the 68k, x86 and ARM64 kernels. All operations work byte by byte with
 *               no alignment or byte-order assumptions, in both external and header-only linkage
 *               modes (see q9k_base.h).
 *
 *               Freestanding kernels and drivers that also need the standard C symbols memset,
 *               memcpy, memcmp and strlen compile q9k_string.c with Q9K_PROVIDE_LIBC_STRING (and
 *               -fno-builtin). Define Q9K_PROVIDE_LIBC_MEMMOVE as well if memmove is needed.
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
 * 26-12-06| 0.11| Split optional libc memmove wrapper behind Q9K_PROVIDE_LIBC_MEMMOVE      | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_STRING_H
#define Q9K_STRING_H

#include "q9k_base.h"

/* Byte-wise memory primitives (safe for count == 0; q9k_memmove handles overlapping ranges). */
Q9K_API void *q9k_memcpy(void *dst, const void *src, size_t count);
Q9K_API void *q9k_memmove(void *dst, const void *src, size_t count);
Q9K_API void *q9k_memset(void *dst, int value, size_t count);
Q9K_API int q9k_memcmp(const void *left, const void *right, size_t count);

/* NUL-terminated string primitives (standard C semantics). */
Q9K_API size_t q9k_strlen(const char *text);
Q9K_API size_t q9k_strnlen(const char *text, size_t max_len);
Q9K_API int q9k_strcmp(const char *left, const char *right);
Q9K_API int q9k_strncmp(const char *left, const char *right, size_t max_len);
Q9K_API char *q9k_strncpy(char *dst, const char *src, size_t count);

/* ASCII case folding and Q9-System module name matching. */
Q9K_API uint8_t q9k_tolower_ascii(uint8_t c);
Q9K_API int q9k_strcasecmp_ascii(const char *left, const char *right);
Q9K_API int q9k_strncasecmp_ascii(const char *left, const char *right, size_t max_len);
Q9K_API int q9k_is_modname_char(uint8_t c);
Q9K_API int q9k_modname_eq_nul(const uint8_t *module_name, size_t max_len,
                               const char *target_name);
Q9K_API int q9k_modname_eq_highbit(const uint8_t *module_name, size_t max_len,
                                   const char *target_name);

#if defined(Q9K_PROVIDE_LIBC_STRING)
void *memset(void *destination, int value, size_t count);
void *memcpy(void *destination, const void *source, size_t count);
int memcmp(const void *left, const void *right, size_t count);
size_t strlen(const char *text);
#endif

#if defined(Q9K_PROVIDE_LIBC_MEMMOVE)
void *memmove(void *destination, const void *source, size_t count);
#endif

#ifdef Q9K_HEADER_ONLY
#include "q9k_string.c"
#endif

#endif /* Q9K_STRING_H */
