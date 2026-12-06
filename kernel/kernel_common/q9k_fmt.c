/*-------------------------------------------------------------------------------------------------
 * File:         q9k_fmt.c
 *
 * Description:  Implementation of the minimal freestanding Q9-OS kernel formatter (q9k_vformat,
 *               q9k_format, q9k_vsnprintf, q9k_snprintf). Plain C89/C11, native-width arithmetic
 *               only (no 64-bit division), overflow- and NULL-safe.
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
#include "q9k_fmt.h"
#endif

/* Cap parsed field width to prevent signed int overflow on malformed format strings. */
#define Q9K_FMT_MAX_WIDTH 1000000

typedef struct q9k_fmt_buf_ctx {
    char *buf;
    size_t size;
    size_t pos;
} Q9K_FmtBufCtx;

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_fmt_emit_char
 * Description:  Emits one character through the callback if non-NULL.
 * Parameter:    q9k_fmt_putc_fn putc_fn          output callback (may be NULL)
 *               void *context                    callback context
 *               char c                           character to emit
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE void q9k_fmt_emit_char(q9k_fmt_putc_fn putc_fn, void *context, char c)
{
    if (putc_fn != NULL) {
        putc_fn(context, c);
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_fmt_emit_number
 * Description:  Formats an unsigned magnitude with optional minus sign, padding and field width.
 * Parameter:    q9k_fmt_putc_fn putc_fn          output callback (may be NULL)
 *               void *context                    callback context
 *               uintptr_t value                  unsigned magnitude
 *               unsigned int base                radix (10 or 16)
 *               int upper                        non-zero: upper-case hex digits
 *               int negative                     non-zero: emit leading '-'
 *               int width                        minimum field width
 *               char pad                         pad character (' ' or '0')
 * Return:       int                              number of characters emitted
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE int q9k_fmt_emit_number(q9k_fmt_putc_fn putc_fn, void *context,
                                    uintptr_t value, unsigned int base,
                                    int upper, int negative, int width, char pad)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char buffer[2U * sizeof(uintptr_t) + 8U];
    int length = 0;
    int count = 0;

    do {
        buffer[length++] = digits[value % (uintptr_t)base];
        value /= (uintptr_t)base;
    } while (value != (uintptr_t)0);

    if (negative && pad == '0') {
        q9k_fmt_emit_char(putc_fn, context, '-');
        ++count;
        --width;
        negative = 0;
    }
    for (; width > length + (negative ? 1 : 0); --width) {
        q9k_fmt_emit_char(putc_fn, context, pad);
        ++count;
    }
    if (negative) {
        q9k_fmt_emit_char(putc_fn, context, '-');
        ++count;
    }
    while (length > 0) {
        q9k_fmt_emit_char(putc_fn, context, buffer[--length]);
        ++count;
    }
    return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_fmt_buf_putc
 * Description:  Bounded buffer callback for q9k_vsnprintf. Leaves room for the NUL terminator.
 * Parameter:    void *context                    pointer to Q9K_FmtBufCtx
 *               char c                           character to store
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE void q9k_fmt_buf_putc(void *context, char c)
{
    Q9K_FmtBufCtx *ctx = (Q9K_FmtBufCtx *)context;

    if (ctx->buf != NULL && ctx->size > 0U && ctx->pos < ctx->size - 1U) {
        ctx->buf[ctx->pos] = c;
        ++ctx->pos;
    }
}

Q9K_API int q9k_vformat(q9k_fmt_putc_fn putc_fn, void *context,
                        const char *format, va_list args)
{
    int count = 0;

    if (format == NULL) {
        return 0;
    }

    for (; *format != '\0'; ++format) {
        char pad = ' ';
        int width = 0;

        if (*format != '%') {
            q9k_fmt_emit_char(putc_fn, context, *format);
            ++count;
            continue;
        }
        ++format;

        /* Optional zero flag, decimal field width and (ignored) 'l' modifier. */
        if (*format == '0') {
            pad = '0';
            ++format;
        }
        while (*format >= '0' && *format <= '9') {
            if (width < Q9K_FMT_MAX_WIDTH) {
                width = width * 10 + (*format - '0');
            }
            ++format;
        }
        if (*format == 'l') {
            ++format;
        }

        switch (*format) {
        case 'c':
            q9k_fmt_emit_char(putc_fn, context, (char)va_arg(args, int));
            ++count;
            break;
        case 's': {
            const char *text = va_arg(args, const char *);
            int length = 0;

            if (text == NULL) {
                text = "(null)";
            }
            while (text[length] != '\0') {
                ++length;
            }
            for (; width > length; --width) {
                q9k_fmt_emit_char(putc_fn, context, ' ');
                ++count;
            }
            for (; *text != '\0'; ++text) {
                q9k_fmt_emit_char(putc_fn, context, *text);
                ++count;
            }
            break;
        }
        case 'd': {
            int value = va_arg(args, int);
            /* Negate in unsigned int arithmetic so INT_MIN never overflows. */
            unsigned int uval = (unsigned int)value;
            uintptr_t magnitude = (value < 0)
                ? (uintptr_t)(0U - uval)
                : (uintptr_t)uval;

            count += q9k_fmt_emit_number(putc_fn, context, magnitude, 10U, 0,
                                         value < 0, width, pad);
            break;
        }
        case 'u':
            count += q9k_fmt_emit_number(putc_fn, context,
                                         (uintptr_t)va_arg(args, unsigned int),
                                         10U, 0, 0, width, pad);
            break;
        case 'x':
        case 'X':
            count += q9k_fmt_emit_number(putc_fn, context,
                                         (uintptr_t)va_arg(args, unsigned int),
                                         16U, *format == 'X', 0, width, pad);
            break;
        case 'p':
            count += q9k_fmt_emit_number(putc_fn, context,
                                         (uintptr_t)va_arg(args, void *),
                                         16U, 0, 0,
                                         (int)(2U * sizeof(void *)), '0');
            break;
        case '%':
            q9k_fmt_emit_char(putc_fn, context, '%');
            ++count;
            break;
        case '\0':
            return count;
        default:
            q9k_fmt_emit_char(putc_fn, context, '%');
            q9k_fmt_emit_char(putc_fn, context, *format);
            count += 2;
            break;
        }
    }
    return count;
}

Q9K_API int q9k_format(q9k_fmt_putc_fn putc_fn, void *context,
                       const char *format, ...)
{
    va_list args;
    int count;

    va_start(args, format);
    count = q9k_vformat(putc_fn, context, format, args);
    va_end(args);
    return count;
}

Q9K_API int q9k_vsnprintf(char *buf, size_t size, const char *format, va_list args)
{
    Q9K_FmtBufCtx ctx;
    int total;

    ctx.buf = buf;
    ctx.size = size;
    ctx.pos = 0U;

    if (format == NULL) {
        if (buf != NULL && size > 0U) {
            buf[0] = '\0';
        }
        return 0;
    }

    total = q9k_vformat(q9k_fmt_buf_putc, &ctx, format, args);
    if (buf != NULL && size > 0U) {
        buf[ctx.pos] = '\0';
    }
    return total;
}

Q9K_API int q9k_snprintf(char *buf, size_t size, const char *format, ...)
{
    va_list args;
    int total;

    va_start(args, format);
    total = q9k_vsnprintf(buf, size, format, args);
    va_end(args);
    return total;
}
