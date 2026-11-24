/*
 * File:        q9x86_string.c
 * Description: Freestanding memset/memcpy/memcmp/strlen for the kernel
 *              build (the compiler may also emit calls to them).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#include "q9x86_string.h"

#ifndef Q9X_HOSTED

/*
 * memset
 * Fill a memory range with one byte value.
 *
 * Parameters:
 *   destination - start of the range
 *   value       - fill value (low byte is used)
 *   count       - number of bytes
 * Returns:
 *   destination
 */
void *memset(void *destination, int value, size_t count)
{
    unsigned char *d = (unsigned char *)destination;

    while (count-- != 0U)
        *d++ = (unsigned char)value;
    return destination;
}

/*
 * memcpy
 * Copy a non-overlapping memory range.
 *
 * Parameters:
 *   destination - target range
 *   source      - source range
 *   count       - number of bytes
 * Returns:
 *   destination
 */
void *memcpy(void *destination, const void *source, size_t count)
{
    unsigned char *d = (unsigned char *)destination;
    const unsigned char *s = (const unsigned char *)source;

    while (count-- != 0U)
        *d++ = *s++;
    return destination;
}

/*
 * memcmp
 * Compare two memory ranges byte by byte.
 *
 * Parameters:
 *   left, right - ranges to compare
 *   count       - number of bytes
 * Returns:
 *   <0, 0 or >0 like the C library function.
 */
int memcmp(const void *left, const void *right, size_t count)
{
    const unsigned char *l = (const unsigned char *)left;
    const unsigned char *r = (const unsigned char *)right;

    for (; count != 0U; --count, ++l, ++r) {
        if (*l != *r)
            return (int)*l - (int)*r;
    }
    return 0;
}

/*
 * strlen
 * Length of a NUL-terminated string.
 *
 * Parameters:
 *   text - string
 * Returns:
 *   Number of characters before the terminator.
 */
size_t strlen(const char *text)
{
    size_t length = 0U;

    while (text[length] != '\0')
        ++length;
    return length;
}

#else

/* ISO C forbids an empty translation unit in the hosted build. */
typedef int Q9X_StringUnused;

#endif /* Q9X_HOSTED */
