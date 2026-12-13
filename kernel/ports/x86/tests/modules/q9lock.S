//-------------------------------------------------------------------------------------------------
// File:         q9lock.S
//
// Description:  Test module "q9lock" (user state): asks for the test lock of q9sysmod, which makes
//               it sleep inside the service (system state) while sysgo holds the lock. The exit
//               status tells how the wait ended: 0x10 - got the lock (and released it again) 0x20
//               | sig - woken by a signal; the intercept routine ran after the service had
//               returned 0x7F - unexpected error A kill signal ends it with QErr$PrcAbt once the
//               service returned.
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

#define LOCK_SERVICE 0xE0       /* service of q9sysmod */
#if defined(Q9_INT_LOCK)        /* q9ilock: test lock, kernel by INT 0xFF */
#define LOCK_ACQUIRE 8
#define LOCK_RELEASE 9
#define MOD_NAME     "q9ilock"
#elif defined(Q9_KERNEL_LOCK)   /* q9klock: q9sysmod's kernel lock */
#define LOCK_ACQUIRE 5
#define LOCK_RELEASE 6
#define MOD_NAME     "q9klock"
#else
#define LOCK_ACQUIRE 2
#define LOCK_RELEASE 3
#define MOD_NAME     "q9lock"
#endif
#define E_LOCKLOST   0xE9

/* Static data: the signal seen by the intercept routine (0 = none). */
#define ST_SIGNAL    0
#define ST_SIZE      16

    Q9X_MODHDR 1, 1, 0x80, 0, 1, ST_SIZE, 4096

mod_name:
    .asciz MOD_NAME
msg_wait:
    .ascii MOD_NAME, ": waiting for the lock\n"
    .equ MSG_WAIT_LEN, . - msg_wait
msg_got:
    .ascii MOD_NAME, ": got the lock\n"
    .equ MSG_GOT_LEN, . - msg_got

    .balign 4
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
    movl $0, ST_SIGNAL(%ebx)
    leal (intercept - base)(%esi), %edi
    Q9X_SVC Q9_SVC_ICPT, %edi, %ebx, $0, $0
    Q9X_PRINT msg_wait, MSG_WAIT_LEN
    Q9X_SVC LOCK_SERVICE, $LOCK_ACQUIRE, $0, $0, $0
    testl %eax, %eax
    jnz not_granted
    Q9X_PRINT msg_got, MSG_GOT_LEN
    Q9X_SVC LOCK_SERVICE, $LOCK_RELEASE, $0, $0, $0
    testl %eax, %eax
    jnz failed
    movl ST_SIGNAL(%ebx), %eax
    orl $0x10, %eax
    Q9X_EXIT %eax

not_granted:
    cmpl $E_LOCKLOST, %eax
    jne failed
    movl ST_SIGNAL(%ebx), %eax
    orl $0x20, %eax
    Q9X_EXIT %eax

failed:
    Q9X_EXIT $0x7F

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
