//-------------------------------------------------------------------------------------------------
// File:         q9x86_string.c
//
// Description:  Freestanding memset/memcpy/memcmp/strlen for the kernel build (the compiler may
//               also emit calls to them).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_string.h"

#ifndef Q9X_HOSTED

//-------------------------------------------------------------------------------------------------
// Function:     memset
// Description:  Fill a memory range with one byte value.
// Parameter:    void *destination                start of the range
//               int value                        fill value (low byte is used)
//               size_t count                     number of bytes
// Return:       void *                           destination
//-------------------------------------------------------------------------------------------------
void *memset(void *destination, int value, size_t count)
{
    unsigned char *d = (unsigned char *)destination;

    while (count-- != 0U)
        *d++ = (unsigned char)value;
    return destination;
}

//-------------------------------------------------------------------------------------------------
// Function:     memcpy
// Description:  Copy a non-overlapping memory range.
// Parameter:    void *destination                target range
//               const void *source               source range
//               size_t count                     number of bytes
// Return:       void *                           destination
//-------------------------------------------------------------------------------------------------
void *memcpy(void *destination, const void *source, size_t count)
{
    unsigned char *d = (unsigned char *)destination;
    const unsigned char *s = (const unsigned char *)source;

    while (count-- != 0U)
        *d++ = *s++;
    return destination;
}

//-------------------------------------------------------------------------------------------------
// Function:     memcmp
// Description:  Compare two memory ranges byte by byte.
// Parameter:    const void *left                 ranges to compare
//               const void *right                ranges to compare
//               size_t count                     number of bytes
// Return:       int                              <0, 0 or >0 like the C library function.
//-------------------------------------------------------------------------------------------------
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

//-------------------------------------------------------------------------------------------------
// Function:     strlen
// Description:  Length of a NUL-terminated string.
// Parameter:    const char *text                 string
// Return:       size_t                           Number of characters before the terminator.
//-------------------------------------------------------------------------------------------------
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
