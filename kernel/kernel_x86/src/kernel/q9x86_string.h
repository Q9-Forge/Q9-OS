/*
 * File:        q9x86_string.h
 * Description: Memory/string primitives. Uses the host C library when
 *              built with Q9X_HOSTED, the kernel's own versions otherwise.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#ifndef Q9X86_STRING_H
#define Q9X86_STRING_H

#ifdef Q9X_HOSTED
#include <string.h>
#else
#include <stddef.h>

/* Kernel implementations live in q9x86_string.c (standard C semantics). */
void *memset(void *destination, int value, size_t count);
void *memcpy(void *destination, const void *source, size_t count);
int memcmp(const void *left, const void *right, size_t count);
size_t strlen(const char *text);
#endif

#endif /* Q9X86_STRING_H */
