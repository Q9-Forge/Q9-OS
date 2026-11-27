//-------------------------------------------------------------------------------------------------
// File:         q9sysmod.S
//
// Description:  Test system module "q9sysmod": started by the kernel at coldstart like a Q9 system
//               module. Checks the entry conventions, finds the system globals through FS:[0],
//               calls the kernel through the service entry in the globals and registers services
//               with Q$Ssvc: 0xE0 (test service) and stand-ins for Q$Iofork/Q$Ioexit that check
//               the process descriptors the kernel hands over.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| Operations 11-13 of 0xE0: wake a process, then set an end mark          | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* Static storage of the module (EBX). */
#define ST_GLOBALS  0           /* u32 address of the system globals */
#define ST_COUNTER  4           /* u32 number of test calls of 0xE0 */
#define ST_IOFORK   8           /* u32 number of Q$Iofork calls */
#define ST_IOEXIT   12          /* u32 number of Q$Ioexit calls */
#define ST_BAD      16          /* u32 number of failed descriptor checks */
#define ST_FINDPD   20          /* 20-byte Q$Findpd parameter block */
#define ST_RECORDS  40          /* three 14-byte service records */
#define ST_OWNER    84          /* u32 test lock: owner process ID, 0 = free */
#define ST_NWAIT    88          /* u32 test lock: number of waiters */
#define ST_WAITERS  92          /* u32[4] test lock: waiting process IDs */
#define ST_IRQMARK  112         /* u32 set by the first Q$Irq test routine */
#define ST_IRQHITS  116         /* u32 interrupts taken by the second one */
#define ST_KLOCK    120         /* u32 ID of the kernel lock (Q$Crlk) */
#define ST_USEINT   124         /* u32 non-zero: kernel calls by INT 0xFF */
#define ST_ENDMARK  128         /* u32 set as the last step of operation 11 */
#define ST_SIZE     132

#define LK_OWNER    4           /* kernel lock record: owner ID */
#define LK_FIRST    8           /* kernel lock record: first waiter of the
                                   ring (test only looks whether there is
                                   one) */
#define LK_HEAD_BIAS 0x4C       /* empty ring: record - 0x4C */

#define TEST_VECTOR 0x60        /* software vector for the Q$Irq test */
#define TEST_EAX    0x12345678  /* EAX at the INT, seen by the routine */
#define MAX_WAITERS 4

#define E_NOTOWNER  0xC6        /* lock is not held by the caller */
#define E_LOCKLOST  0xE9        /* woken without getting the lock */

#define OG_SYSCALL   0xA8C      /* service entry in the system globals */
#define OG_PROCTABLE 0x7C       /* process table in the system globals */
#define OD_ID        0x04       /* descriptor: process ID */
#define OD_DATA      0x14       /* descriptor: process data */
#define PDA_MAIN_ID  0x04       /* process data: main process ID */
#define TEST_SERVICE 0xE0       /* function code of the test service */

    /* Type 0x0C (system), attributes 0xA0 = re-entrant + supervisor state. */
    Q9X_MODHDR 0x0C, 1, 0xA0, 0, 2, ST_SIZE, 0

mod_name:
    .asciz "q9sysmod"
msg_ready:
    .ascii "q9sysmod: services registered\n"
    .equ MSG_READY_LEN, . - msg_ready

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     kcall
// Description:  Call a kernel service from system state the way system modules do: load the
//               globals pointer from FS:[0], swap it into EBX and call the service entry stored in
//               the globals.
// Parameter:    EAX                              parameter block
//               EBX                              static storage of this module
// Return:       EAX - error code; all other registers are preserved.
//-------------------------------------------------------------------------------------------------
kcall:
    pushl %ecx
    pushl %edx
    pushl %esi
    movl %fs:0, %edx                    /* system globals */
    movl %edx, %esi
    movl %edx, %ecx
    xchgl %ebx, %esi                    /* EBX = globals, ESI = statics */
    movl OG_SYSCALL(%ecx), %ecx
    movl %esi, %edx                     /* statics survive in EDX */
    call *%ecx
    movl %edx, %ebx                     /* back to our static storage */
    popl %esi
    popl %edx
    popl %ecx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     check_process
// Description:  Check the Q9 view of a process: Q$Findpd must return a descriptor whose ID and
//               process data match, and the process table in the globals must hold the same
//               descriptor. Counts a failure in ST_BAD.
// Parameter:    EDX                              process ID
//               EBX                              static storage
// Return:       Nothing; EAX, ECX, EDX are destroyed.
//-------------------------------------------------------------------------------------------------
check_process:
    movw $Q9_SVC_FINDPD, ST_FINDPD + Q9X_PB_CODE(%ebx)
    movw $Q9X_SVC_EDITION, ST_FINDPD + Q9X_PB_EDITION(%ebx)
    movl $0, ST_FINDPD + Q9X_PB_ERROR(%ebx)
    movl $20, ST_FINDPD + Q9X_PB_PARAMSIZE(%ebx)
    movl %edx, ST_FINDPD + Q9X_FINDPD_ID(%ebx)
    movl $0, ST_FINDPD + Q9X_FINDPD_DESC(%ebx)
    leal ST_FINDPD(%ebx), %eax
    call kcall
    testl %eax, %eax
    jnz check_bad
    movl ST_FINDPD + Q9X_FINDPD_DESC(%ebx), %ecx
    cmpl %edx, OD_ID(%ecx)              /* descriptor carries the ID */
    jne check_bad
    movl OD_DATA(%ecx), %eax            /* process data: main ID */
    testl %eax, %eax
    jz check_bad
    cmpl %edx, PDA_MAIN_ID(%eax)
    jne check_bad
    movl ST_GLOBALS(%ebx), %eax         /* process table entry */
    movl OG_PROCTABLE(%eax), %eax
    cmpl %ecx, (%eax,%edx,4)
    jne check_bad
    ret
check_bad:
    incl ST_BAD(%ebx)
    ret

//-------------------------------------------------------------------------------------------------
// Function:     iofork, ioexit
// Description:  Stand-ins for the I/O manager's Q$Iofork and Q$Ioexit, called by
//               the kernel in the Q9 service convention. Both check the descriptors of the
//               processes named in the block and count their calls.
// Parameter:    EAX                              parameter block
//               EBX                              static storage, 4(%esp) - process descriptor of
//                                                the caller, 8(%esp) - register frame
// Return:       EAX - 0
//-------------------------------------------------------------------------------------------------
iofork:
    incl ST_IOFORK(%ebx)
    pushl %eax
    movl Q9X_IOFORK_PARENT(%eax), %edx
    call check_process
    movl (%esp), %eax
    movl Q9X_IOFORK_CHILD(%eax), %edx
    call check_process
    popl %eax
    xorl %eax, %eax
    ret

ioexit:
    incl ST_IOEXIT(%ebx)
    movl Q9X_IOEXIT_PROCID(%eax), %edx
    call check_process
    xorl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     kernel_block
// Description:  Build a two-word parameter block on the caller's stack area and call the kernel
//               from system state: through the service entry of the system globals, or (ST_USEINT
//               set) with INT 0xFF and EAX = block, the way RBF and the disk drivers call it.
// Parameter:    ECX                              function code
//               EDX                              parameter word 0
//               ESI                              parameter word 1,
//               EBX                              static storage
// Return:       EAX - error code; ECX, EDX, ESI preserved.
//-------------------------------------------------------------------------------------------------
kernel_block:
    subl $20, %esp
    movw %cx, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $20, Q9X_PB_PARAMSIZE(%esp)
    movl %edx, Q9X_PB_P0(%esp)
    movl %esi, Q9X_PB_P1(%esp)
    movl %esp, %eax
    cmpl $0, ST_USEINT(%ebx)
    jne kb_int
    call kcall
    jmp kb_done
kb_int:
    pushl %ecx
    int $Q9X_SVC_VECTOR
    popl %ecx
    movl Q9X_PB_ERROR(%esp), %eax
kb_done:
    addl $20, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     klock_call
// Description:  Call a kernel lock service with a 20-byte block (lock ID in word 0).
// Parameter:    ECX                              function code
//               EDX                              lock ID (or process ID for Q$Ddlk),
//               EBX                              static storage
// Return:       EAX - error code, EDX - word 0 after the call (Q$Crlk: new ID)
//-------------------------------------------------------------------------------------------------
klock_call:
    subl $20, %esp
    movw %cx, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $20, Q9X_PB_PARAMSIZE(%esp)
    movl %edx, Q9X_PB_P0(%esp)
    movl $0, Q9X_PB_P1(%esp)
    movl %esp, %eax
    call kcall
    movl Q9X_PB_P0(%esp), %edx
    addl $20, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     klock_op, klock_query
// Description:  Service 0xE0 operations 5 (Q$Acqlk) and 6 (Q$Rellk) on the
//               kernel lock, and 7: word 0 = 1 when a process waits, word 1 = owner.
// Parameter:    EAX                              parameter block
//               ECX                              operation
//               EBX                              statics
// Return:       EAX - error code of the lock service (0 for the query)
//-------------------------------------------------------------------------------------------------
klock_op:
    cmpl $7, %ecx
    je klock_query
    subl $5, %ecx                       /* 0 acquire, 1 release */
    leal Q9_SVC_ACQLK(%ecx,%ecx), %ecx   /* 135 or 137 */
    movl ST_KLOCK(%ebx), %edx
    jmp klock_call
klock_query:
    movl ST_KLOCK(%ebx), %edx
    movl LK_OWNER(%edx), %ecx
    movl %ecx, Q9X_PB_P1(%eax)
    leal -LK_HEAD_BIAS(%edx), %ecx      /* the empty ring points here */
    cmpl %ecx, LK_FIRST(%edx)
    setne %cl
    movzbl %cl, %ecx
    movl %ecx, Q9X_PB_P0(%eax)
    xorl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     irq_block
// Description:  Install or remove an interrupt routine with Q$Irq.
// Parameter:    ECX                              vector (low word) and priority (high word)
//               EDX                              routine
//               EDI                              statics
//               EBX                              static storage
// Return:       EAX - error code; other registers preserved.
//-------------------------------------------------------------------------------------------------
irq_block:
    subl $Q9X_IRQ_SIZE, %esp
    movw $Q9_SVC_IRQ, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $Q9X_IRQ_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movl %ecx, Q9X_IRQ_VECTOR(%esp)     /* vector and priority */
    movl %edx, Q9X_IRQ_ENTRY(%esp)
    movl %edi, Q9X_IRQ_STATICS(%esp)
    movl %esp, %eax
    call kcall
    addl $Q9X_IRQ_SIZE, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     irq_first, irq_second
// Description:  Q$Irq test routines on TEST_VECTOR. irq_first (priority 5)
//               only marks that it ran and declines with QErr$NotMe; irq_second (priority 10) then
//               takes the interrupt after checking its arguments.
// Parameter:    EAX                              EAX of the interrupted context
//               EBX                              statics of the routine, 4(%esp) - register frame,
//                                                8(%esp) - vector number
// Return:       EAX - 0xB0 (irq_first), 0 (irq_second)
//-------------------------------------------------------------------------------------------------
irq_first:
    movl $1, (%ebx)                     /* statics = &ST_IRQMARK */
    movl $0xB0, %eax
    ret

irq_second:
    cmpl $TEST_VECTOR, 8(%esp)
    jne irq_second_done
    movl 4(%esp), %edx
    cmpl $TEST_VECTOR, 0x28(%edx)       /* vector slot of the frame */
    jne irq_second_done
    cmpl $TEST_EAX, %eax
    jne irq_second_done
    cmpl $1, ST_IRQMARK(%ebx)           /* irq_first ran before */
    jne irq_second_done
    incl ST_IRQHITS(%ebx)
irq_second_done:
    xorl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     remove_waiter
// Description:  Take a process ID out of the waiter list of the test lock.
// Parameter:    EDX                              process ID
//               EBX                              static storage
// Return:       Nothing; ECX and ESI are destroyed.
//-------------------------------------------------------------------------------------------------
remove_waiter:
    xorl %ecx, %ecx
rw_find:
    cmpl ST_NWAIT(%ebx), %ecx
    jae rw_done
    cmpl %edx, ST_WAITERS(%ebx,%ecx,4)
    je rw_found
    incl %ecx
    jmp rw_find
rw_found:
    decl ST_NWAIT(%ebx)
rw_shift:
    cmpl ST_NWAIT(%ebx), %ecx
    jae rw_done
    movl ST_WAITERS + 4(%ebx,%ecx,4), %esi
    movl %esi, ST_WAITERS(%ebx,%ecx,4)
    incl %ecx
    jmp rw_shift
rw_done:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     lock_acquire, lock_release, lock_query
// Description:  A lock that works like the path and
//               device locks of the I/O manager: a waiter queues itself and sleeps with Q$Sleep(0)
//               in system state; the owner hands the lock to the first waiter and wakes it with
//               signal 1 (Q$Send). A waiter woken without the lock (signal, kill) leaves the queue
//               and fails with E_LOCKLOST.
// Parameter:    EDX                              caller's process ID
//               EAX                              parameter block
//               EBX                              statics
// Return:       EAX - 0, E_NOTOWNER or E_LOCKLOST; query: word 0 = number of waiters, word 1 =
//               owner.
//-------------------------------------------------------------------------------------------------
lock_acquire:
    movl ST_OWNER(%ebx), %ecx
    testl %ecx, %ecx
    jz la_take
    cmpl %edx, %ecx
    je la_ok
    movl ST_NWAIT(%ebx), %ecx
    cmpl $MAX_WAITERS, %ecx
    jae la_lost
    movl %edx, ST_WAITERS(%ebx,%ecx,4)
    incl ST_NWAIT(%ebx)
    pushl %esi
    movl $Q9_SVC_SLEEP, %ecx             /* sleep until woken: blocks the */
    pushl %edx                          /* caller inside this service */
    xorl %edx, %edx
    xorl %esi, %esi
    call kernel_block
    popl %edx
    cmpl %edx, ST_OWNER(%ebx)           /* handed over by the owner? */
    je la_woken
    call remove_waiter
    popl %esi
la_lost:
    movl $E_LOCKLOST, %eax
    ret
la_woken:
    popl %esi
    jmp la_ok
la_take:
    movl %edx, ST_OWNER(%ebx)
la_ok:
    xorl %eax, %eax
    ret

lock_release:
    cmpl %edx, ST_OWNER(%ebx)
    jne lr_notowner
    movl $0, ST_OWNER(%ebx)
    cmpl $0, ST_NWAIT(%ebx)
    je la_ok
    pushl %esi
    movl ST_WAITERS(%ebx), %edx         /* first waiter gets the lock */
    movl %edx, ST_OWNER(%ebx)
    call remove_waiter
    movl $Q9_SVC_SEND, %ecx              /* wake it: signal 1 */
    movl $1, %esi
    call kernel_block
    popl %esi
    ret
lr_notowner:
    movl $E_NOTOWNER, %eax
    ret

lock_query:
    movl ST_NWAIT(%ebx), %ecx
    movl %ecx, Q9X_PB_P0(%eax)
    movl ST_OWNER(%ebx), %ecx
    movl %ecx, Q9X_PB_P1(%eax)
    xorl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     wake_mark, mark_query, mark_set
// Description:  Service 0xE0 operations 11-13 for the system-state test q9nopre. 11 clears the
//               end mark, wakes the process in word 1 with signal 1 (Q$Send through the service
//               entry of the globals, with INT 0xFF when word 2 is non-zero) and sets the mark as
//               the last step of the service; 12 returns the mark in word 0; 13 sets the mark to
//               word 1. A process that sees the mark 0 after operation 11 ran while the service
//               was still going on.
// Parameter:    EAX                              parameter block
//               EBX                              statics
// Return:       EAX - error code of Q$Send (11), 0 (12, 13)
//-------------------------------------------------------------------------------------------------
wake_mark:
    movl $0, ST_ENDMARK(%ebx)
    movl Q9X_PB_P2(%eax), %ecx
    movl %ecx, ST_USEINT(%ebx)
    pushl %esi
    movl Q9X_PB_P1(%eax), %edx
    movl $Q9_SVC_SEND, %ecx
    movl $1, %esi
    call kernel_block
    popl %esi
    movl $1, ST_ENDMARK(%ebx)
    ret
mark_query:
    movl ST_ENDMARK(%ebx), %ecx
    movl %ecx, Q9X_PB_P0(%eax)
    xorl %eax, %eax
    ret
mark_set:
    movl Q9X_PB_P1(%eax), %ecx
    movl %ecx, ST_ENDMARK(%ebx)
    xorl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     service
// Description:  Service 0xE0, selected by parameter word 0: 1 - report the counters of the I/O
//               stand-ins (word 0: Q$Iofork calls, word 1: failed descriptor checks << 16 |
//               Q$Ioexit calls) 2, 3, 4 - acquire, release, query the test lock, 11-13 - see
//               wake_mark, other - count the
//               call and report the counter, the caller's code segment and the caller's process ID
//               from its descriptor.
// Parameter:    EAX                              parameter block
//               EBX                              static storage of this module, 4(%esp) - process
//                                                descriptor, 8(%esp) - register frame of the
//                                                caller
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
service:
    movl Q9X_PB_P0(%eax), %ecx
    cmpl $1, %ecx
    je report
    cmpl $11, %ecx
    je wake_mark
    cmpl $12, %ecx
    je mark_query
    cmpl $13, %ecx
    je mark_set
    cmpl $2, %ecx
    jb count_call
    cmpl $10, %ecx
    ja count_call
    movl $0, ST_USEINT(%ebx)
    cmpl $8, %ecx
    jb svc_lock_kind
    movl $1, ST_USEINT(%ebx)            /* 8-10: test lock, INT 0xFF */
    subl $6, %ecx
    jmp svc_test_lock
svc_lock_kind:
    cmpl $5, %ecx
    jae klock_op
svc_test_lock:
    movl 4(%esp), %edx                  /* caller's process ID */
    movl OD_ID(%edx), %edx
    cmpl $3, %ecx
    jb lock_acquire
    je lock_release
    jmp lock_query
count_call:
    incl ST_COUNTER(%ebx)
    movl ST_COUNTER(%ebx), %ecx
    movl %ecx, Q9X_PB_P0(%eax)          /* word 0: call counter */
    movl 8(%esp), %edx
    movzwl 0x30(%edx), %ecx             /* CS slot of the register frame */
    movl %ecx, Q9X_PB_P1(%eax)          /* word 1: caller's code segment */
    movl 4(%esp), %ecx
    movl OD_ID(%ecx), %ecx
    movl %ecx, Q9X_PB_P2(%eax)          /* word 2: caller's process ID */
    xorl %eax, %eax
    ret
report:
    movl ST_IOFORK(%ebx), %ecx
    movl %ecx, Q9X_PB_P0(%eax)
    movl ST_BAD(%ebx), %ecx             /* word 1: failed checks in the */
    shll $16, %ecx                      /* high half, Q$Ioexit calls in */
    orl ST_IOEXIT(%ebx), %ecx           /* the low half */
    movl %ecx, Q9X_PB_P1(%eax)
    xorl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     set_record
// Description:  Fill one 14-byte service record (editions 1-2).
// Parameter:    EDI                              record address
//               CX                               function code
//               EDX                              routine address
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
set_record:
    movw %cx, 0(%edi)
    movl %edx, 2(%edi)
    movl $0, 6(%edi)
    movw $1, 10(%edi)
    movw $2, 12(%edi)
    ret

//-------------------------------------------------------------------------------------------------
// Function:     register_services
// Description:  Register service records with Q$Ssvc through the kernel entry.
// Parameter:    EAX                              number of records
//               ECX                              flags (1 user, 2 system),
//               EDX                              address of the records
//               EBX                              static storage
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
register_services:
    subl $28, %esp
    movw $Q9_SVC_SSVC, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $Q9X_SSVC_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movl %eax, Q9X_SSVC_COUNT(%esp)
    movw %cx, Q9X_SSVC_FLAGS(%esp)
    movl %edx, Q9X_SSVC_TABLE(%esp)
    movl %ebx, Q9X_SSVC_DATA(%esp)
    movl %esp, %eax
    call kcall
    addl $28, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Module entry, called once at coldstart.
// Parameter:    EAX                              system globals
//               EBX                              static storage, 4(%esp) - static storage
// Return:       EAX - 0 when the module is ready, an error number otherwise
//-------------------------------------------------------------------------------------------------
mod_entry:
    pushl %esi
    pushl %edi
    call base
base:
    popl %esi

    /* Step 1: entry conventions. */
    movl %fs:0, %edx
    cmpl %eax, %edx                     /* FS:[0] is the globals pointer */
    jne bad_entry
    cmpl %ebx, 12(%esp)                 /* stack argument = static storage */
    jne bad_entry
    cmpw $0x4AFC, (%eax)                /* coldstart finished */
    jne bad_entry

    /* Step 1a: Q$Initdata rebuilds our statics from our own header (no
     * initialized data: all zero); a text is no module (E_BMID). */
    movl %eax, %edi                     /* keep the globals pointer */
    movl $-1, ST_COUNTER(%ebx)
    pushl %esi
    leal (mod_start - base)(%esi), %edx
    leal (msg_ready - base)(%esi), %eax
    movl %ebx, %esi                     /* word 1: static storage */
    pushl %eax
    movl $Q9_SVC_INITDATA, %ecx
    call kernel_block
    popl %edx                           /* not a module */
    testl %eax, %eax
    jnz initdata_bad
    call kernel_block
    cmpl $0xCD, %eax
    jne initdata_bad
    popl %esi
    cmpl $0, ST_COUNTER(%ebx)
    jne bad_entry
    movl %edi, %eax
    movl %eax, ST_GLOBALS(%ebx)
    movl $0, ST_COUNTER(%ebx)
    movl $0, ST_IOFORK(%ebx)
    movl $0, ST_IOEXIT(%ebx)
    movl $0, ST_BAD(%ebx)

    /* Step 2: the current process (system process) is visible as an
     * Q9 descriptor through the globals. */
    movl 0x80(%eax), %ecx               /* current process descriptor */
    movl OD_ID(%ecx), %edx
    call check_process
    cmpl $0, ST_BAD(%ebx)
    jne bad_entry

    /* Step 2a: Q$Irq. Two routines on a software vector are called in
     * priority order; a third one with priority 0 (exclusive) is refused
     * while the vector is in use. Removal works once per routine. */
    movl $(5 << 16) | TEST_VECTOR, %ecx
    leal (irq_first - base)(%esi), %edx
    leal ST_IRQMARK(%ebx), %edi
    call irq_block
    testl %eax, %eax
    jnz bad_entry
    movl $(10 << 16) | TEST_VECTOR, %ecx
    leal (irq_second - base)(%esi), %edx
    movl %ebx, %edi
    call irq_block
    testl %eax, %eax
    jnz bad_entry
    movl $TEST_VECTOR, %ecx             /* priority 0 */
    leal ST_IRQHITS(%ebx), %edi
    call irq_block
    cmpl $0xD4, %eax                    /* QErr$VctBsy */
    jne bad_entry
    movl $TEST_EAX, %eax
    int $TEST_VECTOR
    cmpl $1, ST_IRQHITS(%ebx)
    jne bad_entry
    movl $TEST_VECTOR, %ecx
    xorl %edx, %edx                     /* routine 0: remove */
    movl %ebx, %edi
    call irq_block
    testl %eax, %eax
    jnz bad_entry
    call irq_block                      /* already gone: QErr$Param */
    cmpl $0xE1, %eax
    jne bad_entry
    leal ST_IRQMARK(%ebx), %edi
    call irq_block
    testl %eax, %eax
    jnz bad_entry

    /* Step 2a2: Q$Allprc gives a new process ID and descriptor; Q$Retpd
     * returns it once (then QErr$IPrcID). */
    movl $Q9_SVC_ALLPRC, %ecx
    xorl %edx, %edx
    call klock_call
    testl %eax, %eax
    jnz bad_entry
    testl %edx, %edx
    jz bad_entry
    movl $Q9_SVC_RETPD, %ecx
    call klock_call                     /* EDX: the ID */
    testl %eax, %eax
    jnz bad_entry
    movl $Q9_SVC_RETPD, %ecx
    call klock_call
    cmpl $0xE0, %eax
    jne bad_entry

    /* Step 2b: kernel locks. Create the lock used by operations 5-7;
     * the system process takes it conditionally and again (it owns it
     * already) and releases it. An address that is no lock gives 0xC6.
     * Q$Ddlk refuses a wait that would close a cycle (0xFE). */
    movl $Q9_SVC_CRLK, %ecx
    xorl %edx, %edx
    call klock_call
    testl %eax, %eax
    jnz bad_entry
    movl %edx, ST_KLOCK(%ebx)
    movl $Q9_SVC_CAQLK, %ecx
    call klock_call
    testl %eax, %eax
    jnz bad_entry
    movl $Q9_SVC_ACQLK, %ecx
    call klock_call
    testl %eax, %eax
    jnz bad_entry
    movl $Q9_SVC_RELLK, %ecx
    call klock_call
    testl %eax, %eax
    jnz bad_entry
    cmpl $0, LK_OWNER(%edx)             /* free again */
    jne bad_entry
    movl $Q9_SVC_ACQLK, %ecx
    leal ST_RECORDS(%ebx), %edx         /* not a lock */
    call klock_call
    cmpl $0xC6, %eax
    jne bad_entry
    movl $Q9_SVC_DDLK, %ecx
    movl $1, %edx                       /* we (process 1) wait for 1 */
    call klock_call
    testl %eax, %eax
    jnz bad_entry
    movl $Q9_SVC_DDLK, %ecx
    movl $1, %edx                       /* now that is a cycle */
    call klock_call
    cmpl $0xFE, %eax
    jne bad_entry
    movl $Q9_SVC_DDLK, %ecx
    xorl %edx, %edx                     /* clear */
    call klock_call
    testl %eax, %eax
    jnz bad_entry

    /* Step 3: test service for user and system state. */
    leal ST_RECORDS(%ebx), %edi
    movw $TEST_SERVICE, %cx
    leal (service - base)(%esi), %edx
    call set_record
    movl $1, %eax
    movl $3, %ecx
    leal ST_RECORDS(%ebx), %edx
    call register_services
    testl %eax, %eax
    jnz failed

    /* Step 4: Q$Iofork and Q$Ioexit for system state only. */
    leal ST_RECORDS + 14(%ebx), %edi
    movw $Q9_IO_IOFORK, %cx
    leal (iofork - base)(%esi), %edx
    call set_record
    leal ST_RECORDS + 28(%ebx), %edi
    movw $Q9_IO_IOEXIT, %cx
    leal (ioexit - base)(%esi), %edx
    call set_record
    movl $2, %eax
    movl $2, %ecx
    leal ST_RECORDS + 14(%ebx), %edx
    call register_services
    testl %eax, %eax
    jnz failed

    leal (msg_ready - base)(%esi), %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %edx, $MSG_READY_LEN, $0, $0
    xorl %eax, %eax
failed:
    popl %edi
    popl %esi
    ret

initdata_bad:
    popl %esi
bad_entry:
    movl $0xE1, %eax
    jmp failed

mod_end:
