/*
 * File:        q9x86_console.h
 * Description: Kernel console on the first serial port (COM1) and
 *              system shutdown.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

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
