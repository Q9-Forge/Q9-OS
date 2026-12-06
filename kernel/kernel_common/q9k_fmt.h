/*-------------------------------------------------------------------------------------------------
 * File:         q9k_fmt.h
 *
 * Description:  Minimal freestanding printf-style formatter shared by the Q9-OS kernels. Supports
 *               both callback output (q9k_vformat / q9k_format) and bounded buffer formatting
 *               (q9k_vsnprintf / q9k_snprintf). Uses native-width arithmetic only (no 64-bit
 *               division on 32-bit targets).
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
 *
 * Supported format specifiers:
 *   %c %s %d %u %x %X %p %% with optional '0' pad flag, decimal field width (e.g. %08x, %5d),
 *   and optional 'l' modifier (ignored on 32-bit/native-int arguments).
 *   A NULL string argument prints "(null)". A dangling '%' at end of format stops cleanly; an
 *   unknown specifier prints '%' followed by the specifier character verbatim.
 */

#ifndef Q9K_FMT_H
#define Q9K_FMT_H

#include <stdarg.h>

#include "q9k_base.h"

/* Output callback: emit one formatted character. */
typedef void (*q9k_fmt_putc_fn)(void *context, char c);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_vformat
 * Description:  Formats text according to format and args, emitting each character through
 *               putc_fn (if non-NULL). Returns the total number of characters formatted (0 if
 *               format is NULL).
 * Parameter:    q9k_fmt_putc_fn putc_fn          output callback (may be NULL to count only)
 *               void *context                    opaque pointer forwarded to putc_fn
 *               const char *format               format string
 *               va_list args                     argument list
 * Return:       int                              number of formatted characters
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_vformat(q9k_fmt_putc_fn putc_fn, void *context,
                        const char *format, va_list args);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_format
 * Description:  Variadic convenience wrapper around q9k_vformat.
 * Parameter:    q9k_fmt_putc_fn putc_fn          output callback (may be NULL to count only)
 *               void *context                    opaque pointer forwarded to putc_fn
 *               const char *format               format string
 * Return:       int                              number of formatted characters
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_format(q9k_fmt_putc_fn putc_fn, void *context,
                       const char *format, ...);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_vsnprintf
 * Description:  Formats text into a bounded NUL-terminated buffer. Writes at most (size - 1)
 *               characters plus NUL when buf != NULL and size > 0. Returns the full length that
 *               would have been written (excluding NUL), or 0 if format is NULL.
 * Parameter:    char *buf                        destination buffer (may be NULL)
 *               size_t size                      buffer capacity in bytes
 *               const char *format               format string
 *               va_list args                     argument list
 * Return:       int                              full formatted length (excluding NUL)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_vsnprintf(char *buf, size_t size, const char *format, va_list args);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_snprintf
 * Description:  Variadic convenience wrapper around q9k_vsnprintf.
 * Parameter:    char *buf                        destination buffer (may be NULL)
 *               size_t size                      buffer capacity in bytes
 *               const char *format               format string
 * Return:       int                              full formatted length (excluding NUL)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_snprintf(char *buf, size_t size, const char *format, ...);

#ifdef Q9K_HEADER_ONLY
#include "q9k_fmt.c"
#endif

#endif /* Q9K_FMT_H */
