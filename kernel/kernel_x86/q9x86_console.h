//-------------------------------------------------------------------------------------------------
// File:         q9x86_console.h
//
// Description:  Kernel console on the first serial port (COM1) and system shutdown.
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

#ifndef Q9X86_CONSOLE_H
#define Q9X86_CONSOLE_H

#include <stdint.h>

/* Initialize COM1 (115200 8N1, polled). */
void Q9X_ConsoleInit(void);

/* Write raw text of a given length ('\n' becomes CR LF). */
void Q9X_ConsoleWrite(const char *text, uint32_t length);

/* Formatted kernel message; one call is printed without interleaving. */
void Q9X_KPrintf(const char *format, ...);

/* Stop the system; the test build reports failed/passed to QEMU. */
void Q9X_Shutdown(int failed) __attribute__((noreturn));

#endif /* Q9X86_CONSOLE_H */
