//-------------------------------------------------------------------------------------------------
// File:         q9utf8.h
//
// Description:  UTF-8 rules shared by keyboard, line editor and window driver. Bytes that do not
//               form a character stand for themselves and take one column each.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-30| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------
#ifndef Q9_UTF8_H
#define Q9_UTF8_H
#include <stdint.h>

#define Q9_UTF8_MAX 4U                  // longest character in bytes

//-------------------------------------------------------------------------------------------------
// Function:     q9_utf8_need
// Description:  Length of the character that a byte starts.
// Parameter:    uint8_t lead                     first byte
// Return:       unsigned                         2 to 4, or 1 for ASCII and bytes that start none
//-------------------------------------------------------------------------------------------------
static inline unsigned q9_utf8_need(uint8_t lead)
{
    return lead < 0xc2 || lead > 0xf4 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_utf8_next
// Description:  Check a following byte. Overlong forms, surrogates and values above U+10FFFF fail.
// Parameter:    uint8_t lead                     first byte
//               unsigned index                   position of c in the character, from 1
//               uint8_t c                        byte to check
// Return:       int                              1 if c continues the character
//-------------------------------------------------------------------------------------------------
static inline int q9_utf8_next(uint8_t lead, unsigned index, uint8_t c)
{
    uint8_t low = 0x80, high = 0xbf;
    if (index == 1) {
        if (lead == 0xe0) low = 0xa0;
        if (lead == 0xed) high = 0x9f;
        if (lead == 0xf0) low = 0x90;
        if (lead == 0xf4) high = 0x8f;
    }
    return index < q9_utf8_need(lead) && c >= low && c <= high;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_utf8_size
// Description:  Bytes of the character at p.
// Parameter:    const uint8_t *p                 text
//               unsigned left                    bytes available, at least 1
// Return:       unsigned                         1 to 4
//-------------------------------------------------------------------------------------------------
static inline unsigned q9_utf8_size(const uint8_t *p, unsigned left)
{
    unsigned need = q9_utf8_need(p[0]);
    if (need > left) return 1;
    for (unsigned i = 1; i < need; i++)
        if (!q9_utf8_next(p[0], i, p[i])) return 1;
    return need;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_utf8_back
// Description:  Bytes of the character that ends at an offset.
// Parameter:    const uint8_t *text              start of the text
//               unsigned at                      offset behind the character, at least 1
// Return:       unsigned                         1 to 4
//-------------------------------------------------------------------------------------------------
static inline unsigned q9_utf8_back(const uint8_t *text, unsigned at)
{
    for (unsigned n = 2; n <= Q9_UTF8_MAX && n <= at; n++)
        if (q9_utf8_need(text[at - n]) == n && q9_utf8_size(text + at - n, n) == n) return n;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_utf8_columns
// Description:  Screen columns of a text range.
// Parameter:    const uint8_t *text              start of the text
//               unsigned from, to                byte range
// Return:       unsigned                         number of characters
//-------------------------------------------------------------------------------------------------
static inline unsigned q9_utf8_columns(const uint8_t *text, unsigned from, unsigned to)
{
    unsigned columns = 0;
    for (; from < to; columns++) from += q9_utf8_size(text + from, to - from);
    return columns;
}
#endif
