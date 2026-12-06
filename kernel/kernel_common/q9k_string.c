/*-------------------------------------------------------------------------------------------------
 * File:         q9k_string.c
 *
 * Description:  Freestanding memory/string primitives and Q9-System module name comparisons
 *               (see q9k_string.h). Compiled once per program, or pulled in by the header in
 *               header-only mode (Q9K_HEADER_ONLY, see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Compare pointers via uintptr_t in q9k_memmove to avoid relational UB     | gud
 * 26-12-06| 0.12| Split optional libc memmove wrapper behind Q9K_PROVIDE_LIBC_MEMMOVE      | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include "q9k_string.h"

#ifndef Q9K_STRING_C
#define Q9K_STRING_C

#define Q9K_HIGHBIT_MASK 0x80U  /* bit 7 terminator of a 68k module name */
#define Q9K_ASCII_MASK   0x7FU  /* low 7 bits of a module name character */

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_memcpy
 * Description:  Copies count bytes from src to dst (non-overlapping ranges). Returns dst
 *               unchanged when count is zero.
 * Parameter:    void *dst                        target buffer
 *               const void *src                  source buffer
 *               size_t count                     number of bytes
 * Return:       void *                           dst
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void *q9k_memcpy(void *dst, const void *src, size_t count)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;

    if (count == 0U || dst == NULL || src == NULL)
        return dst;
    for (i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_memmove
 * Description:  Copies count bytes from src to dst, handling overlapping ranges safely.
 * Parameter:    void *dst                        target buffer
 *               const void *src                  source buffer
 *               size_t count                     number of bytes
 * Return:       void *                           dst
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void *q9k_memmove(void *dst, const void *src, size_t count)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;

    if (count == 0U || dst == NULL || src == NULL || d == s)
        return dst;
    if ((uintptr_t)d < (uintptr_t)s) {
        for (i = 0U; i < count; ++i)
            d[i] = s[i];
    } else {
        for (i = count; i > 0U; --i)
            d[i - 1U] = s[i - 1U];
    }
    return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_memset
 * Description:  Fills count bytes at dst with (uint8_t)value.
 * Parameter:    void *dst                        target buffer
 *               int value                        fill byte (low 8 bits used)
 *               size_t count                     number of bytes
 * Return:       void *                           dst
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void *q9k_memset(void *dst, int value, size_t count)
{
    uint8_t *d = (uint8_t *)dst;
    uint8_t fill = (uint8_t)value;
    size_t i;

    if (count == 0U || dst == NULL)
        return dst;
    for (i = 0U; i < count; ++i)
        d[i] = fill;
    return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_memcmp
 * Description:  Compares count bytes of left and right as unsigned bytes.
 * Parameter:    const void *left                 first buffer
 *               const void *right                second buffer
 *               size_t count                     number of bytes
 * Return:       int                              <0, 0 or >0
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_memcmp(const void *left, const void *right, size_t count)
{
    const uint8_t *l = (const uint8_t *)left;
    const uint8_t *r = (const uint8_t *)right;
    size_t i;

    if (count == 0U || left == right)
        return 0;
    for (i = 0U; i < count; ++i) {
        if (l[i] != r[i])
            return (int)l[i] - (int)r[i];
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strlen
 * Description:  Returns the length of a NUL-terminated string.
 * Parameter:    const char *text                 NUL-terminated string
 * Return:       size_t                           number of bytes before NUL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API size_t q9k_strlen(const char *text)
{
    size_t length = 0U;

    if (text == NULL)
        return 0U;
    while (text[length] != '\0')
        ++length;
    return length;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strnlen
 * Description:  Returns the length of text, reading at most max_len bytes.
 * Parameter:    const char *text                 string buffer
 *               size_t max_len                   maximum number of bytes to inspect
 * Return:       size_t                           bytes before NUL, or max_len
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API size_t q9k_strnlen(const char *text, size_t max_len)
{
    size_t length = 0U;

    if (text == NULL)
        return 0U;
    while (length < max_len && text[length] != '\0')
        ++length;
    return length;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strcmp
 * Description:  Compares two NUL-terminated strings byte by byte as unsigned bytes.
 * Parameter:    const char *left                 first string
 *               const char *right                second string
 * Return:       int                              <0, 0 or >0
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_strcmp(const char *left, const char *right)
{
    const uint8_t *l = (const uint8_t *)left;
    const uint8_t *r = (const uint8_t *)right;

    while (*l != 0U && *l == *r) {
        ++l;
        ++r;
    }
    return (int)*l - (int)*r;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strncmp
 * Description:  Compares at most max_len bytes of two strings as unsigned bytes.
 * Parameter:    const char *left                 first string
 *               const char *right                second string
 *               size_t max_len                   maximum number of bytes to compare
 * Return:       int                              <0, 0 or >0
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_strncmp(const char *left, const char *right, size_t max_len)
{
    const uint8_t *l = (const uint8_t *)left;
    const uint8_t *r = (const uint8_t *)right;
    size_t i;

    for (i = 0U; i < max_len; ++i) {
        if (l[i] != r[i] || l[i] == 0U)
            return (int)l[i] - (int)r[i];
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strncpy
 * Description:  Copies up to count bytes from src to dst, padding any remaining bytes with NUL.
 * Parameter:    char *dst                        target buffer
 *               const char *src                  source string
 *               size_t count                     buffer size in bytes
 * Return:       char *                           dst
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API char *q9k_strncpy(char *dst, const char *src, size_t count)
{
    size_t i = 0U;

    if (count == 0U || dst == NULL || src == NULL)
        return dst;
    while (i < count && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    while (i < count) {
        dst[i] = '\0';
        ++i;
    }
    return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_tolower_ascii
 * Description:  Folds an ASCII uppercase letter ('A'..'Z') to lowercase; leaves every other byte
 *               unchanged.
 * Parameter:    uint8_t c                        input byte
 * Return:       uint8_t                          folded byte
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint8_t q9k_tolower_ascii(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z')
        return (uint8_t)(c + ((uint8_t)'a' - (uint8_t)'A'));
    return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strcasecmp_ascii
 * Description:  Compares two NUL-terminated strings ignoring ASCII letter case.
 * Parameter:    const char *left                 first string
 *               const char *right                second string
 * Return:       int                              <0, 0 or >0
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_strcasecmp_ascii(const char *left, const char *right)
{
    const uint8_t *l = (const uint8_t *)left;
    const uint8_t *r = (const uint8_t *)right;

    for (;;) {
        uint8_t a = q9k_tolower_ascii(*l);
        uint8_t b = q9k_tolower_ascii(*r);

        if (a != b || a == 0U)
            return (int)a - (int)b;
        ++l;
        ++r;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_strncasecmp_ascii
 * Description:  Compares at most max_len bytes of two strings ignoring ASCII letter case.
 * Parameter:    const char *left                 first string
 *               const char *right                second string
 *               size_t max_len                   maximum number of bytes to compare
 * Return:       int                              <0, 0 or >0
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_strncasecmp_ascii(const char *left, const char *right, size_t max_len)
{
    const uint8_t *l = (const uint8_t *)left;
    const uint8_t *r = (const uint8_t *)right;
    size_t i;

    for (i = 0U; i < max_len; ++i) {
        uint8_t a = q9k_tolower_ascii(l[i]);
        uint8_t b = q9k_tolower_ascii(r[i]);

        if (a != b || a == 0U)
            return (int)a - (int)b;
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_is_modname_char
 * Description:  Checks whether a byte is a valid Q9-System module name character (ASCII letters,
 *               digits, '_', '.' or '$').
 * Parameter:    uint8_t c                        character byte
 * Return:       int                              Q9K_TRUE if allowed, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_is_modname_char(uint8_t c)
{
    return ((c >= (uint8_t)'0' && c <= (uint8_t)'9') ||
            (c >= (uint8_t)'A' && c <= (uint8_t)'Z') ||
            (c >= (uint8_t)'a' && c <= (uint8_t)'z') ||
            c == (uint8_t)'_' || c == (uint8_t)'.' || c == (uint8_t)'$')
        ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_modname_eq_nul
 * Description:  Case-insensitive compare of a NUL-terminated module name (bounded by max_len)
 *               with a NUL-terminated target name. Never reads past max_len bytes of module_name.
 * Parameter:    const uint8_t *module_name       name inside the module
 *               size_t max_len                   readable bytes at module_name
 *               const char *target_name          NUL-terminated target name
 * Return:       int                              Q9K_TRUE if equal, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_modname_eq_nul(const uint8_t *module_name, size_t max_len,
                               const char *target_name)
{
    size_t i;

    if (module_name == NULL || target_name == NULL)
        return Q9K_FALSE;
    for (i = 0U; i < max_len; ++i) {
        uint8_t a = module_name[i];
        uint8_t b = (uint8_t)target_name[i];

        if (q9k_tolower_ascii(a) != q9k_tolower_ascii(b))
            return Q9K_FALSE;
        if (a == 0U)
            return Q9K_TRUE;
    }
    return Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_modname_eq_highbit
 * Description:  Case-insensitive compare of a module name (terminated by NUL or by bit 7 set on
 *               its last character, bounded by max_len) with a searched name that ends at its
 *               first non-module-name character (e.g. a path separator).
 * Parameter:    const uint8_t *module_name       name inside the module
 *               size_t max_len                   readable bytes at module_name
 *               const char *target_name          searched name (may be followed by path text)
 * Return:       int                              Q9K_TRUE if equal, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_modname_eq_highbit(const uint8_t *module_name, size_t max_len,
                                   const char *target_name)
{
    size_t i;

    if (module_name == NULL || target_name == NULL)
        return Q9K_FALSE;
    for (i = 0U; i < max_len; ++i) {
        uint8_t a = module_name[i];
        uint8_t b = (uint8_t)target_name[i];
        uint8_t a_end = (uint8_t)(a & Q9K_HIGHBIT_MASK);

        if (a == 0U)
            return q9k_is_modname_char(b) ? Q9K_FALSE : Q9K_TRUE;

        a = q9k_tolower_ascii((uint8_t)(a & Q9K_ASCII_MASK));
        b = q9k_tolower_ascii((uint8_t)(b & Q9K_ASCII_MASK));
        if (a != b)
            return Q9K_FALSE;

        if (a_end != 0U) {
            uint8_t next = (uint8_t)target_name[i + 1U];

            return (next == 0U ||
                    !q9k_is_modname_char((uint8_t)(next & Q9K_ASCII_MASK)))
                ? Q9K_TRUE : Q9K_FALSE;
        }
    }
    return Q9K_FALSE;
}

#if defined(Q9K_PROVIDE_LIBC_STRING) && !defined(Q9K_HEADER_ONLY)

/*-------------------------------------------------------------------------------------------------
 * Function:     memset / memcpy / memcmp / strlen
 * Description:  Freestanding standard C wrappers delegating to q9k_* for kernels and drivers
 *               built with -fno-builtin.
 * Parameter:    standard C parameters
 * Return:       standard C return values
 *-------------------------------------------------------------------------------------------------
 */
void *memset(void *destination, int value, size_t count)
{
    return q9k_memset(destination, value, count);
}

void *memcpy(void *destination, const void *source, size_t count)
{
    return q9k_memcpy(destination, source, count);
}

int memcmp(const void *left, const void *right, size_t count)
{
    return q9k_memcmp(left, right, count);
}

size_t strlen(const char *text)
{
    return q9k_strlen(text);
}

#endif /* Q9K_PROVIDE_LIBC_STRING && !Q9K_HEADER_ONLY */

#if defined(Q9K_PROVIDE_LIBC_MEMMOVE) && !defined(Q9K_HEADER_ONLY)

/*-------------------------------------------------------------------------------------------------
 * Function:     memmove
 * Description:  Optional freestanding standard C memmove wrapper delegating to q9k_memmove.
 *               Kept separate from Q9K_PROVIDE_LIBC_STRING so drivers that provide their own
 *               memmove do not collide at link time.
 * Parameter:    standard C parameters
 * Return:       destination
 *-------------------------------------------------------------------------------------------------
 */
void *memmove(void *destination, const void *source, size_t count)
{
    return q9k_memmove(destination, source, count);
}

#endif /* Q9K_PROVIDE_LIBC_MEMMOVE && !Q9K_HEADER_ONLY */

#endif /* Q9K_STRING_C */
