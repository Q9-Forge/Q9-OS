//-------------------------------------------------------------------------------------------------
// File:         q9x86_fmt.h
//
// Description:  Minimal printf-style formatter writing through a character callback (portable,
//               host-testable). Thin compatibility facade over kernel_common/q9k_fmt.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-06| 0.11| Forward Q9X_PutcFn and Q9X_VFormat to kernel_common/q9k_fmt              | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_FMT_H
#define Q9X86_FMT_H

#include "../kernel_common/q9k_fmt.h"

/* Output callback: emit one character. */
typedef q9k_fmt_putc_fn Q9X_PutcFn;

/*
 * Format text. Supported: %c %s %d %u %x %X %p %% with optional '0' flag
 * and field width (e.g. %08x). Returns the number of characters emitted.
 */
#define Q9X_VFormat q9k_vformat

#endif /* Q9X86_FMT_H */
