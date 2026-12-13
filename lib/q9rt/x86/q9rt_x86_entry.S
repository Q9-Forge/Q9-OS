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

#include "module_header.inc"
    Q9X_MODHDR 1, 1, 0x80, 0, 1, Q9X_MOD_DATA, Q9X_MOD_STACK, flat=1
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
