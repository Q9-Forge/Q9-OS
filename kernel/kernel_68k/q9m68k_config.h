//-------------------------------------------------------------------------------------------------
// File:         q9m68k_config.h
//
// Description:  Build-time selection of the kernel variant, allocator, CPU and MMU mode. Every
//               kernel file includes it. Variant and allocator must be chosen explicitly with
//               -D (no silent default, so the wrong variant is never built by accident).
// Owner:        cla / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| Process descriptor size $2000 with the system stack; one definition      | cla
// 26-11-27| 0.12| P$usp and the user-mode start SR of programs                             | cla
// 26-11-28| 0.13| Descriptor size at run time from the init module (D_ProcSz)              | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Kernel variant (one of):
//   Q9M_KERNEL_ATOMIC       small: no debugger services, no multi-user protection, no MMU
//                           protection, no module/user id checks
//   Q9M_KERNEL_DEVELOPMENT  full: all of it, plus the memory/module trace on the console
// Allocator (one of):
//   Q9M_ALLOC_STANDARD      16-byte granularity
//   Q9M_ALLOC_BUDDY         binary buddy (power-of-two blocks), not implemented yet
// CPU: build.sh sets one Q9M_CPU_*; host tests default to the 68000. Q9M_HAS_MMU and
// Q9M_HAS_FPU are set only by the CPU profile or an explicit override.

#ifndef Q9KERNEL_CONFIG_H
#define Q9KERNEL_CONFIG_H

// Host tests do not run build.sh: default to the plain 68000 instruction set.
#if !defined(Q9M_CPU_68000) && !defined(Q9M_CPU_68010) && \
    !defined(Q9M_CPU_68020) && !defined(Q9M_CPU_68030) && \
    !defined(Q9M_CPU_68040) && !defined(Q9M_CPU_68060) && \
    !defined(Q9M_CPU_CPU32)
#define Q9M_CPU_68000 1
#endif

#if ((defined(Q9M_CPU_68000) ? 1 : 0) + \
     (defined(Q9M_CPU_68010) ? 1 : 0) + \
     (defined(Q9M_CPU_68020) ? 1 : 0) + \
     (defined(Q9M_CPU_68030) ? 1 : 0) + \
     (defined(Q9M_CPU_68040) ? 1 : 0) + \
     (defined(Q9M_CPU_68060) ? 1 : 0) + \
     (defined(Q9M_CPU_CPU32) ? 1 : 0)) != 1
#error "Exactly one Q9M_CPU_* target must be selected"
#endif

#if defined(Q9M_HAS_MMU) && defined(Q9M_CPU_68000)
#error "Q9M_HAS_MMU is not allowed on a 68000 target"
#endif
#if defined(Q9M_HAS_MMU) && defined(Q9M_CPU_68010)
#error "Q9M_HAS_MMU is not allowed on a 68010 target"
#endif
#if defined(Q9M_HAS_FPU) && (defined(Q9M_CPU_68000) || defined(Q9M_CPU_68010))
#error "Q9M_HAS_FPU needs a CPU profile with FPU support or an external FPU build"
#endif

#if !defined(Q9M_MMU_FLAT) && !defined(Q9M_MMU_HARDWARE)
#define Q9M_MMU_FLAT 1
#endif
#if defined(Q9M_MMU_FLAT) && defined(Q9M_MMU_HARDWARE)
#error "Q9M_MMU_FLAT and Q9M_MMU_HARDWARE exclude each other"
#endif
#if defined(Q9M_MMU_HARDWARE) && !defined(Q9M_HAS_MMU)
#error "Q9M_MMU_HARDWARE needs Q9M_HAS_MMU"
#endif

#if !defined(Q9M_KERNEL_ATOMIC) && !defined(Q9M_KERNEL_DEVELOPMENT)
#error "No kernel variant selected: build with -DQ9M_KERNEL_ATOMIC or -DQ9M_KERNEL_DEVELOPMENT"
#endif

// Start with the real start-up process (1) or the old scheduler test processes (0).
#ifndef Q9M_BOOT_STARTUP
#define Q9M_BOOT_STARTUP 1
#endif
#if defined(Q9M_KERNEL_ATOMIC) && defined(Q9M_KERNEL_DEVELOPMENT)
#error "Q9M_KERNEL_ATOMIC and Q9M_KERNEL_DEVELOPMENT exclude each other"
#endif

#if !defined(Q9M_ALLOC_STANDARD) && !defined(Q9M_ALLOC_BUDDY)
#error "No allocator selected: build with -DQ9M_ALLOC_STANDARD or -DQ9M_ALLOC_BUDDY"
#endif
#if defined(Q9M_ALLOC_STANDARD) && defined(Q9M_ALLOC_BUDDY)
#error "Q9M_ALLOC_STANDARD and Q9M_ALLOC_BUDDY exclude each other"
#endif

// Diagnosis output exists in the development kernel only.
#if defined(Q9M_KERNEL_DEVELOPMENT)
#define Q9M_MEMTRACE_COMPILETIME 1
#else
#define Q9M_MEMTRACE_COMPILETIME 0
#endif

// Process descriptor: the fields lie in $000..$3FF, the system stack of the process in the rest
// of the block, from Q9M_PROCDESC_SYSSTK_OFF up to the end (grows down from the end). The guard
// long "Jimi" at its lowest address shows a stack overflow, as in the reference kernel.
// Size as in the reference kernel: D_ProcSz ($3E2) = $400 + system stack, rounded up to
// Q9M_PROCDESC_ROUND; the stack size comes from the init module (word $7E), at least
// Q9M_SYSSTK_MIN (smaller values are ignored with the warning of the reference kernel). The C
// kernel adds Q9M_SYSSTK_RESERVE: its services need more stack than the reference kernel
// (measured 2026-11-28 with the regression: at most $578 bytes, in the I/O manager emulator
// test). q9m68k_tables.c sets D_ProcSz at start-up; on the target every user reads it from
// there. Host tests use a fixed size and may define smaller ones before the include.
#define Q9M_PROCDESC_FIXED       0x400UL   // fields part of the descriptor
#define Q9M_PROCDESC_ROUND       16UL      // descriptor size granularity
#define Q9M_SYSSTK_MIN           0x5DCUL   // minimum stack size of the init module (reference)
#define Q9M_SYSSTK_RESERVE       0x600UL   // additional stack of the C kernel
#define Q9M_INIT_OFF_SYSSTK      0x7EUL    // init module: system stack size (word)
#ifndef Q9_D_PROCSZ_ADDR
#define Q9_D_PROCSZ_ADDR         0x3E2UL   // D_ProcSz (word), see q9m68k_sysglob.h
#endif
#ifndef Q9M_PROCDESC_SIZE
#if defined(_OSK)
#define Q9M_PROCDESC_SIZE        ((unsigned long)*(volatile unsigned short *)Q9_D_PROCSZ_ADDR)
#else
#define Q9M_PROCDESC_SIZE        0x2000UL  // host tests
#endif
#endif
#ifndef Q9M_PROCDESC_SYSSTK_OFF
#define Q9M_PROCDESC_SYSSTK_OFF  0x400UL   // lowest address of the system stack (guard long)
#endif
// Whether descriptors have a system stack part (host tests may use smaller descriptors).
#if defined(_OSK)
#define Q9M_PROCDESC_HAS_SYSSTK  1
#else
#define Q9M_PROCDESC_HAS_SYSSTK  (Q9M_PROCDESC_SIZE > Q9M_PROCDESC_SYSSTK_OFF)
#endif
#define Q9M_SYSSTK_GUARD         0x4A696D69UL  // "Jimi"
// Saved user stack pointer of a process that is not running (P$usp, as in the reference
// kernel); the switch paths of q9m68k_entry.a save and load USP there.
#ifndef Q9M_PROCDESC_USP_OFF
#define Q9M_PROCDESC_USP_OFF     0x0CUL
#endif
// Status register of a program at its start: user mode, interrupt mask 0. Kernel processes
// (idle, built-in test processes) keep Q9M_INITIAL_SR (supervisor).
#define Q9M_USER_SR              0x0000U

#endif // Q9KERNEL_CONFIG_H
