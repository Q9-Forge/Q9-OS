/*
 * File:        q9x86_fmt.c
 * Description: Minimal printf-style formatter for kernel diagnostics.
 *              Uses only native-width arithmetic (no 64-bit division).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#include "q9x86_fmt.h"

#include <stddef.h>
#include <stdint.h>

/*
 * emit_number
 * Print an unsigned number with optional sign, padding and field width.
 *
 * Parameters:
 *   putc, context - output callback
 *   value         - magnitude
 *   base          - 10 or 16
 *   upper         - non-zero: upper-case hex digits
 *   negative      - non-zero: prefix a minus sign
 *   width, pad    - minimum field width and pad character
 * Returns:
 *   Number of characters emitted.
 */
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

/*
 * Q9X_VFormat
 * Expand a format string through the output callback.
 *
 * Parameters:
 *   putc, context - output callback
 *   format        - format string (see q9x86_fmt.h for the subset)
 *   args          - argument list
 * Returns:
 *   Number of characters emitted.
 */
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
            for (; width > length; --width) {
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
