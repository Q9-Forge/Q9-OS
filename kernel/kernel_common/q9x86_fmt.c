//-------------------------------------------------------------------------------------------------
// File:         q9x86_fmt.c
//
// Description:  Minimal printf-style formatter for kernel diagnostics. Uses only native-width
//               arithmetic (no 64-bit division).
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

#include "q9x86_fmt.h"

#include <stddef.h>
#include <stdint.h>

//-------------------------------------------------------------------------------------------------
// Function:     emit_number
// Description:  Print an unsigned number with optional sign, padding and field width.
// Parameter:    Q9X_PutcFn putc                  output callback
//               void *context                    passed unchanged to the callback
//               uintptr_t value                  magnitude
//               unsigned base                    10 or 16
//               int upper                        non-zero: upper-case hex digits
//               int negative                     non-zero: prefix a minus sign
//               int width                        minimum field width
//               char pad                         pad character (' ' or '0')
// Return:       int                              Number of characters emitted.
//-------------------------------------------------------------------------------------------------
static int emit_number(Q9X_PutcFn putc, void *context, uintptr_t value,
                       unsigned base, int upper, int negative,
                       int width, char pad)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char buffer[2 * sizeof(uintptr_t) + 8];
    int length = 0;
    int count = 0;

    /* Digits are produced in reverse order. */
    do {
        buffer[length++] = digits[value % base];
        value /= base;
    } while (value != 0U);

    if (negative && pad == '0') {
        putc(context, '-');
        ++count;
        --width;
        negative = 0;
    }
    for (; width > length + (negative ? 1 : 0); --width) {
        putc(context, pad);
        ++count;
    }
    if (negative) {
        putc(context, '-');
        ++count;
    }
    while (length > 0) {
        putc(context, buffer[--length]);
        ++count;
    }
    return count;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_VFormat
// Description:  Expand a format string through the output callback.
// Parameter:    Q9X_PutcFn putc                  output callback
//               void *context                    passed unchanged to the callback
//               const char *format               format string (see q9x86_fmt.h for the subset)
//               va_list args                     argument list
// Return:       int                              Number of characters emitted.
//-------------------------------------------------------------------------------------------------
int Q9X_VFormat(Q9X_PutcFn putc, void *context, const char *format, va_list args)
{
    int count = 0;

    for (; *format != '\0'; ++format) {
        char pad = ' ';
        int width = 0;

        if (*format != '%') {
            putc(context, *format);
            ++count;
            continue;
        }
        ++format;

        /* Optional zero flag, field width and (ignored) 'l' modifier. */
        if (*format == '0') {
            pad = '0';
            ++format;
        }
        while (*format >= '0' && *format <= '9')
            width = width * 10 + (*format++ - '0');
        if (*format == 'l')
            ++format;

        switch (*format) {
        case 'c':
            putc(context, (char)va_arg(args, int));
            ++count;
            break;
        case 's': {
            const char *text = va_arg(args, const char *);
            int length = 0;

            if (text == NULL)
                text = "(null)";
            while (text[length] != '\0')
                ++length;
            for (; width > length; --width) {   /* right-aligned in the field */
                putc(context, ' ');
                ++count;
            }
            for (; *text != '\0'; ++text) {
                putc(context, *text);
                ++count;
            }
            break;
        }
        case 'd': {
            int value = va_arg(args, int);
            /* Negate in unsigned arithmetic, so INT_MIN does not overflow. */
            uintptr_t magnitude = value < 0
                ? (uintptr_t)0 - (uintptr_t)value : (uintptr_t)value;

            count += emit_number(putc, context, magnitude, 10U, 0,
                                 value < 0, width, pad);
            break;
        }
        case 'u':
            count += emit_number(putc, context, va_arg(args, unsigned int),
                                 10U, 0, 0, width, pad);
            break;
        case 'x':
        case 'X':
            count += emit_number(putc, context, va_arg(args, unsigned int),
                                 16U, *format == 'X', 0, width, pad);
            break;
        case 'p':
            count += emit_number(putc, context,
                                 (uintptr_t)va_arg(args, void *), 16U, 0, 0,
                                 (int)(2 * sizeof(void *)), '0');
            break;
        case '%':
            putc(context, '%');
            ++count;
            break;
        case '\0':
            return count;               /* dangling '%' at the end */
        default:
            putc(context, '%');         /* unknown: print it verbatim */
            putc(context, *format);
            count += 2;
            break;
        }
    }
    return count;
}
