//-------------------------------------------------------------------------------------------------
// File:         q9thread.S
//
// Description:  Test module "q9thread" (user state) for the thread services 25 (create), 30
//               (thread exit) and 42 (control): - without threads, thread exit and control give
//               QErr$Permit; - thread 1 (own stack in our statics) gets the argument in EAX and
//               our statics in EBX, sees the exchanged word with the value it had at creation,
//               keeps its own value across a switch and ends with thread exit; - thread 2 (stack
//               allocated by the kernel, edition 2) sleeps; detach works once (then 0xB0001),
//               unknown operation 0xD0, unknown thread 0xE0; - Q$Exit 0x44 ends the process with
//               thread 2. Failures end the process with 0x70 + step.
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

#include "q9x86_svcnum.h"
#include "modmac.inc"

#define ST_WORD      0          /* word exchanged at switches */
#define ST_DONE      4          /* thread 1 finished its checks */
#define ST_COUNT     8          /* thread 1 adds its argument here */
#define ST_MAINEBX   12         /* our static data pointer */
#define ST_TERR      16         /* failing step of thread 1, 0 = none */
#define ST_STACK     32         /* stack area of thread 1 */
#define STACK_SIZE   1024
#define ST_SIZE      (ST_STACK + STACK_SIZE)
#define TH_AREA      48         /* room for a thread create block */
#define ARGUMENT     5

    Q9X_MODHDR 1, 1, 0x80, 0, 1, ST_SIZE, 4096

mod_name:
    .asciz "q9thread"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     thcreate
// Description:  Service 25 with argument ARGUMENT and the caller's priority.
// Parameter:    EDX                              entry
//               ECX                              stack top
//               EDI                              exchanged word (0 = none),
//               EBP                              stack size to allocate (0: edition 1 block)
// Return:       EAX - error code, EDX - thread ID, ECX - stack top
//-------------------------------------------------------------------------------------------------
thcreate:
    subl $TH_AREA, %esp
    movw $Q9_SVC_THCREATE, Q9X_PB_CODE(%esp)
    movw $1, Q9X_PB_EDITION(%esp)
    movl $40, Q9X_PB_PARAMSIZE(%esp)
    testl %ebp, %ebp
    jz 1f
    movw $2, Q9X_PB_EDITION(%esp)
    movl $Q9X_THC_BLOCK2, Q9X_PB_PARAMSIZE(%esp)
1:
    movl $0, Q9X_PB_ERROR(%esp)
    movl $0, Q9X_THC_ID(%esp)
    movl $0, Q9X_THC_PRIORITY(%esp)
    movl $0, Q9X_THC_FLAGS(%esp)
    movl %ecx, Q9X_THC_STACK(%esp)
    movl %edx, Q9X_THC_ENTRY(%esp)
    movl $ARGUMENT, Q9X_THC_ARG(%esp)
    movl %edi, Q9X_THC_TLS(%esp)
    movl %ebp, Q9X_THC_STKSIZE(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    movl Q9X_THC_ID(%esp), %edx
    movl Q9X_THC_STACK(%esp), %ecx
    addl $TH_AREA, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (position independent, ESI = run address of "base").
// Parameter:    EBX                              static data
// Return:       Never; ends with Q$Exit (0x44, or 0x70 + failing step).
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    movl %ebx, ST_MAINEBX(%ebx)
    movl $0, ST_DONE(%ebx)
    movl $0, ST_COUNT(%ebx)
    movl $0, ST_TERR(%ebx)

    Q9X_SVC Q9_SVC_THEXIT, $0, $0, $0, $0        /* no threads yet */
    cmpl $0xA4, %eax
    jne fail1
    Q9X_SVC Q9_SVC_THCTL, $1, $1, $0, $0
    cmpl $0xA4, %eax
    jne fail1

    /* Thread 1: own stack, exchanged word (value 0x11 at creation). */
    movl $0x11, ST_WORD(%ebx)
    leal (thread1 - base)(%esi), %edx
    leal ST_SIZE(%ebx), %ecx
    leal ST_WORD(%ebx), %edi
    xorl %ebp, %ebp
    call thcreate
    testl %eax, %eax
    jnz fail2
    Q9X_SVC Q9_SVC_ID, $0, $0, $0, $0            /* our ID in EDX */
    leal ST_WORD(%ebx), %ecx                    /* our own value: 0x33 */
    Q9X_SVC Q9_SVC_THCTL, $2, %edx, %ecx, $0
    testl %eax, %eax
    jnz fail3
    movl $0x33, ST_WORD(%ebx)
wait1:
    cmpl $0, ST_DONE(%ebx)
    jne done1
    Q9X_SVC Q9_SVC_SLEEP, $1, $0, $0, $0
    jmp wait1
done1:
    cmpl $0, ST_TERR(%ebx)
    jne fail4
    cmpl $ARGUMENT, ST_COUNT(%ebx)
    jne fail4
    cmpl $0x33, ST_WORD(%ebx)                   /* ours again */
    jne fail5

    /* Thread 2: edition 2, the kernel allocates 4 KiB of stack. */
    leal (thread2 - base)(%esi), %edx
    xorl %ecx, %ecx
    xorl %edi, %edi
    movl $4096, %ebp
    call thcreate
    testl %eax, %eax
    jnz fail6
    testl %ecx, %ecx
    jz fail6
    movl %edx, %ebp                             /* thread 2 ID */
    Q9X_SVC Q9_SVC_THCTL, $1, %ebp, $0, $0       /* detach */
    testl %eax, %eax
    jnz fail7
    Q9X_SVC Q9_SVC_THCTL, $1, %ebp, $0, $0       /* again */
    cmpl $0xB0001, %eax
    jne fail7
    Q9X_SVC Q9_SVC_THCTL, $3, %ebp, $0, $0
    cmpl $0xD0, %eax
    jne fail8
    Q9X_SVC Q9_SVC_THCTL, $1, $999, $0, $0
    cmpl $0xE0, %eax
    jne fail8
    Q9X_EXIT $0x44                              /* takes thread 2 along */

fail1:
    Q9X_EXIT $0x71
fail2:
    Q9X_EXIT $0x72
fail3:
    Q9X_EXIT $0x73
fail4:
    Q9X_EXIT $0x74
fail5:
    Q9X_EXIT $0x75
fail6:
    Q9X_EXIT $0x76
fail7:
    Q9X_EXIT $0x77
fail8:
    Q9X_EXIT $0x78

//-------------------------------------------------------------------------------------------------
// Function:     thread1
// Description:  EAX = argument, EBX = statics of the process. Checks the start values, adds the
//               argument, keeps its own word value across a switch and ends with thread exit
//               (status 7).
// Parameter:    void                             no parameter
// Return:       never; ends with service 30
//-------------------------------------------------------------------------------------------------
thread1:
    cmpl ST_MAINEBX(%ebx), %ebx
    jne t_bad1
    cmpl $0x11, ST_WORD(%ebx)                   /* value at creation */
    jne t_bad2
    movl $0x22, ST_WORD(%ebx)
    addl %eax, ST_COUNT(%ebx)
    Q9X_SVC Q9_SVC_SLEEP, $2, $0, $0, $0         /* the main thread runs */
    cmpl $0x22, ST_WORD(%ebx)                   /* our value is back */
    jne t_bad3
    jmp t_end
t_bad1:
    movl $1, ST_TERR(%ebx)
    jmp t_end
t_bad2:
    movl $2, ST_TERR(%ebx)
    jmp t_end
t_bad3:
    movl $3, ST_TERR(%ebx)
t_end:
    movl $1, ST_DONE(%ebx)
    Q9X_SVC Q9_SVC_THEXIT, $7, $0, $0, $0
    ud2                                         /* not reached */

//-------------------------------------------------------------------------------------------------
// Function:     thread2
// Description:  Second thread: sleep until the process ends.
// Parameter:    void                             no parameter
// Return:       never
//-------------------------------------------------------------------------------------------------
thread2:
    Q9X_SVC Q9_SVC_SLEEP, $0, $0, $0, $0
    jmp thread2

mod_end:
