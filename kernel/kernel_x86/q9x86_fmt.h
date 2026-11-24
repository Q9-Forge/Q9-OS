//-------------------------------------------------------------------------------------------------
// File:         q9x86_fmt.h
//
// Description:  Minimal printf-style formatter writing through a character callback (portable,
//               host-testable).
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
