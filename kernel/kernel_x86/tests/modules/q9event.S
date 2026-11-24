//-------------------------------------------------------------------------------------------------
// File:         q9event.S
//
// Description:  Test module "q9event" (user state): links the event "q9evt" created by sysgo and
//               waits until its value is 1. The exit status tells how the wait ended: 0x40 | value
//               - the wait was satisfied (value seen) 0x50 | signal - a signal ended it (intercept
//               ran) 0x7D - signal reported, intercept missing 0x7E - link failed, 0x7F other
//               error Started with parameters it takes the usemaphore "q9usem" instead (see
//               usema_mode).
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

#define ST_SIGNAL    0          /* signal seen by the intercept routine */
#define ST_SIZE      16
#define BLOCK        40         /* room for a Q$Event block */

    Q9X_MODHDR 1, 1, 0x80, 0, 1, ST_SIZE, 4096

mod_name:
    .asciz "q9event"
name_evt:
    .asciz "q9evt"
name_usem:
    .asciz "q9usem"
msg_wait:
    .ascii "q9event: waiting for the event\n"
    .equ MSG_WAIT_LEN, . - msg_wait

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     evcall
// Description:  Issue Q$Event with the block at EDI (fields filled by the caller).
// Parameter:    EAX                              operation
//               EDI                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
evcall:
    movw $Q9_SVC_EVENT, Q9X_PB_CODE(%edi)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%edi)
    movl $0, Q9X_PB_ERROR(%edi)
    movl $Q9X_EV_BLOCK, Q9X_PB_PARAMSIZE(%edi)
    movw %ax, Q9X_EV_OP(%edi)
    movl %edi, %eax
    movl %edi, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%edi), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (position independent, ESI = run address of "base").
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit (status see file header).
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    cmpl $0, Q9X_FP_PARSIZE(%eax)
    jne usema_mode
    movl $0, ST_SIGNAL(%ebx)
    leal (intercept - base)(%esi), %edi
    Q9X_SVC Q9_SVC_ICPT, %edi, %ebx, $0, $0
    subl $BLOCK, %esp
    movl %esp, %edi

    leal (name_evt - base)(%esi), %edx
    movl %edx, Q9X_EV_LINK_NAME(%edi)
    movl $Q9X_EVOP_LINK, %eax
    call evcall
    testl %eax, %eax
    jnz link_failed
    movl Q9X_EV_ID(%edi), %ebp          /* event ID */

    Q9X_PRINT msg_wait, MSG_WAIT_LEN
    movl %ebp, Q9X_EV_ID(%edi)
    movl $1, Q9X_EV_MIN(%edi)
    movl $1, Q9X_EV_MAX(%edi)
    movl $Q9X_EVOP_WAIT, %eax
    call evcall
    movl %eax, %edx                     /* result of the wait */
    movl Q9X_EV_VALUE(%edi), %ecx
    pushl %ecx
    movl Q9X_EV_SIGNAL(%edi), %ecx
    pushl %ecx

    movl %ebp, Q9X_EV_ID(%edi)          /* unlink in every case */
    movl $Q9X_EVOP_UNLNK, %eax
    call evcall
    popl %ecx                           /* signal */
    popl %eax                           /* value */

    testl %edx, %edx
    jnz not_satisfied
    andl $0x0F, %eax
    orl $0x40, %eax
    Q9X_EXIT %eax

not_satisfied:
    cmpl $0xE9, %edx
    jne failed
    cmpl ST_SIGNAL(%ebx), %ecx          /* intercept saw the same signal */
    jne no_intercept
    andl $0x0F, %ecx
    orl $0x50, %ecx
    Q9X_EXIT %ecx
no_intercept:
    Q9X_EXIT $0x7D
link_failed:
    Q9X_EXIT $0x7E
failed:
    Q9X_EXIT $0x7F

//-------------------------------------------------------------------------------------------------
// Function:     usema_mode
// Description:  Started with parameters: link the usemaphore "q9usem", wait for it (P) and end
//               while owning it, without V. Exit status 0x60 when P succeeded, 0x61 when the link
//               failed, 0x62 when P failed.
// Parameter:    void                             no parameter
// Return:       never; ends with Q$Exit
//-------------------------------------------------------------------------------------------------
usema_mode:
    subl $BLOCK, %esp
    movl %esp, %edi
    leal (name_usem - base)(%esi), %edx
    movl %edx, Q9X_EV_LINK_NAME(%edi)
    movl $(Q9X_EVOP_LINK | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    jnz usema_link_failed
    movl $1, Q9X_EV_MIN(%edi)
    movl $1, Q9X_EV_MAX(%edi)
    movl $(Q9X_EVOP_WAIT | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    jnz usema_p_failed
    Q9X_EXIT $0x60                      /* ends as the owner */
usema_link_failed:
    Q9X_EXIT $0x61
usema_p_failed:
    Q9X_EXIT $0x62

//-------------------------------------------------------------------------------------------------
// Function:     intercept
// Description:  Signal intercept routine: remember the signal, then Q$Rte.
// Parameter:    EAX                              signal code
//               EBX                              static data (intercept data)
// Return:       Never (Q$Rte resumes the interrupted context).
//-------------------------------------------------------------------------------------------------
intercept:
    movl %eax, ST_SIGNAL(%ebx)
    Q9X_SVC Q9_SVC_RTE, $0, $0, $0, $0

mod_end:
