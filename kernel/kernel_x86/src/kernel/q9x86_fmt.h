/*
 * File:        q9x86_fmt.h
 * Description: Minimal printf-style formatter writing through a
 *              character callback (portable, host-testable).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#ifndef Q9X86_FMT_H
#define Q9X86_FMT_H

#include <stdarg.h>

/* Output callback: emit one character. */
typedef void (*Q9X_PutcFn)(void *context, char c);

/*
 * Format text. Supported: %c %s %d %u %x %X %p %% with optional '0' flag
 * and field width (e.g. %08x). Returns the number of characters emitted.
 */
int Q9X_VFormat(Q9X_PutcFn putc, void *context, const char *format, va_list args);

#endif /* Q9X86_FMT_H */
