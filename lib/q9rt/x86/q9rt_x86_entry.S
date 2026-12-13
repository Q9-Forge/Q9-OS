//-------------------------------------------------------------------------------------------------
// File:         q9rt_x86_entry.S
//
// Description:  Common Q9/x86 user program module header, entry point and syscall trampoline.
//               Compile with -DQ9X_MOD_NAME=\"prog\" -DQ9X_MOD_DATA=<bytes> -DQ9X_MOD_STACK=<bytes>.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"

#ifndef Q9X_MOD_NAME
#define Q9X_MOD_NAME    "q9prog"
#endif
#ifndef Q9X_MOD_DATA
#define Q9X_MOD_DATA    256
#endif
#ifndef Q9X_MOD_STACK
#define Q9X_MOD_STACK   8192
#endif

#define MOD_TYPE        0x01        /* program module */
#define MOD_LANG        0x01        /* machine code */
#define MOD_ATTR        0x80        /* re-entrant, user state */
#define MOD_EDITION     1

    .section .text.q9head, "ax"
    .globl mod_start
    .hidden mod_start
mod_start:
    .word 0x4AFC                        /* 0x00 sync */
    .word 0x0002                        /* 0x02 sysrev */
    .long 0                             /* 0x04 size (set by q9x86_modfix) */
    .long 0                             /* 0x08 owner */
    .long mod_name - mod_start          /* 0x0C name */
    .word 0x0555                        /* 0x10 access */
    .word (MOD_TYPE << 8) | MOD_LANG    /* 0x12 type/language */
    .word (MOD_ATTR << 8) | 0           /* 0x14 attributes/revision */
    .word MOD_EDITION                   /* 0x16 edition */
    .long 0, 0, 0                       /* 0x18 needs, share, symbol */
    .long mod_entry - mod_start         /* 0x24 exec */
    .long 0                             /* 0x28 excpt */
    .long Q9X_MOD_DATA                  /* 0x2C data */
    .long Q9X_MOD_STACK                 /* 0x30 stack */
    .long 0, 0, 0, 0                    /* 0x34 idata, idref, init, term */
    .long 0, 0                          /* 0x44 dbias, cbias */
    .word 0                             /* 0x4C ident */
    .long 0, 0                          /* 0x4E spare */
    .word 0                             /* 0x56 parity (set by q9x86_modfix) */
mod_name:
    .asciz Q9X_MOD_NAME
    .balign 4

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Program entry called by the x86 kernel with:
//                 EAX = fork parameter record (Q9X_ForkParam *)
//                 EBX = process static data area (size = Q9X_MOD_DATA, zeroed by kernel)
//                 ESP = parameter copy (stack grows down)
//               Calls q9_main(state, fp) and terminates cleanly via q9_exit(rc).
//-------------------------------------------------------------------------------------------------
mod_entry:
#ifdef Q9_PRIVATE_IMAGE
    // Keep 512 bytes for the common runtime. Apply only offsets verified
    // by the packager, to this process's copy of the linked C image.
    pushl %eax
    call 2f
2:  popl %esi
    subl $(2b-mod_start),%esi
    leal 512(%ebx),%edi
    movl %edi,%edx
    movl (copy_size-mod_start)(%esi),%ecx
    cld
    rep movsb
    lodsl
    movl %eax,%ecx
    jecxz 4f
3:  lodsl
    addl %edx,(%edx,%eax)
    loop 3b
4:  popl %eax
    addl $(run_program-mod_start),%edx
    jmp *%edx
    .globl copy_size
copy_size: .long 0
run_program:
#endif
    andl $-16, %esp
    subl $8, %esp
    pushl %eax                          /* arg 2: const Q9X_ForkParam *fp */
    pushl %ebx                          /* arg 1: void *state */
    call q9_main
    addl $8, %esp
    pushl %eax                          /* exit status */
    call q9_exit
1:
    ud2

//-------------------------------------------------------------------------------------------------
// Function:     q9rt_syscall
// Description:  Invoke a Q9/x86 system call via INT 0xFF.
// Parameter:    4(%esp)                          parameter block pointer
// Return:       EAX - error code from Q9X_PB_ERROR
//-------------------------------------------------------------------------------------------------
    .globl q9rt_syscall
    .hidden q9rt_syscall
q9rt_syscall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %eax, %ecx
    int $Q9X_SVC_VECTOR
    movl 8(%esp), %ecx
    movl Q9X_PB_ERROR(%ecx), %eax
    popl %ebx
    ret
