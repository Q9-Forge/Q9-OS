//-------------------------------------------------------------------------------------------------
// File:         q9child.S
//
// Description:  Test module "q9child" (user state): checks that it runs in ring 3, prints three
//               ticks with a short sleep in between, then returns (exit through the stub).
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

    Q9X_MODHDR 1, 1, 0x80, 0, 2, 0, 4096

mod_name:
    .asciz "q9child"
msg_tick:
    .ascii "q9child: tick\n"
    .equ MSG_TICK_LEN, . - msg_tick

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (position independent, ESI = run address of "base").
// Parameter:    EAX                              process parameter
//               EBX                              static data base
// Return:       EAX - exit status: 0, or 9 when not running in ring 3
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    movw %cs, %ax                       /* privilege level = CS bits 0-1 */
    andl $3, %eax
    cmpl $3, %eax
    jne wrong_ring

    /* Request system memory and never return it: the kernel has to
     * release it at exit (checked by the boot test's leak check). */
    Q9X_SVC Q9_SVC_SRQMEM, $0, $200, $0, $0
    testl %eax, %eax
    jnz wrong_ring

    movl $3, %edi                       /* loop counter */
loop:
    Q9X_PRINT msg_tick, MSG_TICK_LEN
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0
    decl %edi
    jnz loop
    Q9X_EXIT $0

wrong_ring:
    Q9X_EXIT $9

mod_end:
