/*-------------------------------------------------------------------------------------------------
 * File:         q9k_base.h
 *
 * Description:  Base definitions of kernel_common, the CPU-independent part shared by the 68k,
 *               x86 and ARM64 kernels: fixed-width types and the linkage mode of the shared
 *               functions (external or header-only). Plain C89/C11, no compiler extensions
 *               beyond an optional inline keyword.
 * Owner:        afoe / gud
 * Version:      0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Provide uintptr_t fallback under Q9K_NO_STDINT                           | gud
 * 26-12-06| 0.12| Provide int16_t and int32_t fallbacks under Q9K_NO_STDINT                | gud
 *---------+-----+--------------------------------------------------------------------------+------
 *
 * Linkage modes (chosen by the including translation unit, the same for the whole unit):
 *   default            Every q9k_ function has external linkage. Exactly one translation unit
 *                      of the program compiles the matching q9k_*.c file (directly or through
 *                      #include). Used by the 68k kernel, whose compiler has no inline keyword.
 *   Q9K_HEADER_ONLY    Defined before the first q9k_ header: every q9k_ function becomes
 *                      "static inline" and the headers pull in their implementation. Used by
 *                      the clang-built x86 and ARM64 kernels and their host tests, where the
 *                      same kernel sources are linked into many separate test programs.
 *
 * Fixed-width types come from <stdint.h>. A compiler without <stdint.h> (the 68k cross
 * compiler) defines Q9K_NO_STDINT; it then gets the same names from the typedefs below, which
 * assume a 32-bit int.
 */

#ifndef Q9K_BASE_H
#define Q9K_BASE_H

#include <stddef.h>

#ifdef Q9K_NO_STDINT
typedef unsigned char  uint8_t;
typedef signed short   int16_t;
typedef unsigned short uint16_t;
typedef signed int     int32_t;
typedef unsigned int   uint32_t;
typedef size_t         uintptr_t;
/* Fails to compile when the assumptions above do not hold. */
typedef char q9k_check_int16_size[(sizeof(int16_t) == 2U) ? 1 : -1];
typedef char q9k_check_uint16_size[(sizeof(uint16_t) == 2U) ? 1 : -1];
typedef char q9k_check_int32_size[(sizeof(int32_t) == 4U) ? 1 : -1];
typedef char q9k_check_uint32_size[(sizeof(uint32_t) == 4U) ? 1 : -1];
typedef char q9k_check_uintptr_size[(sizeof(uintptr_t) == sizeof(void *)) ? 1 : -1];
#else
#include <stdint.h>
#endif

/* Inline keyword for the header-only mode: C99 and later, or the GNU spelling that clang and
 * gcc also accept in C89 mode. Header-only mode needs one of them (unused static functions
 * would otherwise cause warnings). */
#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)
#define Q9K_INLINE inline
#elif defined(__GNUC__) || defined(__clang__)
#define Q9K_INLINE __inline__
#else
#define Q9K_INLINE
#endif

/* Storage class of every shared function (Q9K_API) and of internal helpers of the q9k_*.c files
 * (Q9K_PRIVATE); the mode is fixed by the first include. */
#ifdef Q9K_HEADER_ONLY
#define Q9K_MODE_HEADER_ONLY 1
#define Q9K_API     static Q9K_INLINE
#define Q9K_PRIVATE static Q9K_INLINE
#else
#define Q9K_MODE_HEADER_ONLY 0
#define Q9K_API
#define Q9K_PRIVATE static
#endif

/* Result values of the q9k_ check functions. */
#define Q9K_FALSE 0
#define Q9K_TRUE  1

#endif /* Q9K_BASE_H */

/* Outside the include guard: catch a translation unit that mixes both linkage modes. */
#if defined(Q9K_HEADER_ONLY) && (Q9K_MODE_HEADER_ONLY == 0)
#error "kernel_common: Q9K_HEADER_ONLY defined after a q9k_ header was included without it"
#endif
#if !defined(Q9K_HEADER_ONLY) && (Q9K_MODE_HEADER_ONLY == 1)
#error "kernel_common: Q9K_HEADER_ONLY undefined after a q9k_ header was included with it"
#endif
