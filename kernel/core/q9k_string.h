//-------------------------------------------------------------------------------------------------
// File:         q9k_string.h
//
// Description:  Memory/string primitives. Uses the host C library when built with Q9X_HOSTED, the
//               kernel's own versions otherwise.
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

#ifndef Q9X86_STRING_H
#define Q9X86_STRING_H

#ifdef Q9X_HOSTED
#include <string.h>
#else
#include <stddef.h>

/* Kernel implementations live in q9k_string.c (standard C semantics). */
void *memset(void *destination, int value, size_t count);
void *memcpy(void *destination, const void *source, size_t count);
void *memmove(void *,const void *,size_t);
int memcmp(const void *left, const void *right, size_t count);
size_t strlen(const char *text);
#endif

#endif /* Q9X86_STRING_H */
