//-------------------------------------------------------------------------------------------------
// File:         q9nopre.S
//
// Description:  Test module "q9nopre": system state is not preempted, also when a process entered
//               the service through the service entry of the system globals (without INT 0xFF).
//               The module carries the supervisor-state attribute and runs in ring 0. Three runs,
//               each with a child (this module again) of higher priority:
//               - "entry", "int": the child sleeps; we call operation 11 of the test service 0xE0
//                 (q9sysmod) through the entry. The service wakes the child with a nested Q$Send
//                 (through the entry, then with INT 0xFF) and sets its end mark only afterwards.
//                 The switch must wait until the service is done: the child asks for the mark
//                 (operation 12) and ends with 0x10 + mark, so it must end with 0x11.
//               - "kill": the child sleeps through the entry; we send it the kill signal. The kill
//                 must wait until the child is back in its own code: there it sets the mark to 1
//                 (operation 13) before the kill ends it (QErr$PrcAbt).
//               Each run is reported ("q9nopre: <run> mark <mark>"); the exit status is 0 when all
//               runs passed, otherwise bit 0, 1, 2 for the failed runs.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Initial version                                                          | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

#define TEST_SERVICE 0xE0       /* test service of q9sysmod */
#define OP_WAKE_MARK 11         /* wake the process in word 1, then set the end mark */
#define OP_MARK      12         /* word 0: end mark */
#define OP_SET_MARK  13         /* end mark = word 1 */
#define OG_SYSCALL   0xA8C      /* service entry in the system globals */
#define PRIO_STEP    50         /* the child runs this much above the parent */
#define CHILD_BASE   0x10       /* exit status of a waking child: 0x10 + end mark */
#define KILL_LOST    0x20       /* exit status of the kill child when the kill got lost */
#define SIG_KILL     0          /* kill signal */
#define ERR_PRCABT   0xE4       /* exit status after the kill signal */
#define MSG_DIGITS   20         /* position of the two digits in a report line */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, Q9X_PB_MAXSIZE bytes */
#define W_LINE       40         /* report line, 24 bytes */
#define W_PRIO       64         /* own priority */
#define W_SIZE       68

    /* Attributes 0xA0 = re-entrant + supervisor state: runs in ring 0. */
    Q9X_MODHDR 1, 1, 0xA0, 0, 1, 0, 4096

mod_name:
    .asciz "q9nopre"
par_wake:
    .asciz "c"
par_kill:
    .asciz "k"
txt_entry:
    .ascii "q9nopre: entry mark ??\n"
    .equ TXT_LEN, . - txt_entry
txt_int:
    .ascii "q9nopre: int   mark ??\n"
txt_kill:
    .ascii "q9nopre: kill  mark ??\n"
hex:
    .ascii "0123456789abcdef"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     clear_block
// Description:  Clear the parameter words of the block at EDI and set its header.
// Parameter:    EAX                              function code
//               EDI                              parameter block
// Return:       Nothing; ECX destroyed
//-------------------------------------------------------------------------------------------------
clear_block:
    movw %ax, Q9X_PB_CODE(%edi)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%edi)
    movl $0, Q9X_PB_ERROR(%edi)
    movl $Q9X_PB_MAXSIZE, Q9X_PB_PARAMSIZE(%edi)
    movl $Q9X_PB_P0, %ecx
cb_loop:
    movl $0, (%edi, %ecx)
    addl $4, %ecx
    cmpl $Q9X_PB_MAXSIZE, %ecx
    jb cb_loop
    ret

//-------------------------------------------------------------------------------------------------
// Function:     entry_call
// Description:  Call a service the way system modules do: through the service entry in the
//               system globals (FS:[0]), without INT 0xFF.
// Parameter:    EDI                              parameter block
// Return:       EAX - error code; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
entry_call:
    pushl %ebx
    movl %fs:0, %ebx                    /* system globals */
    movl OG_SYSCALL(%ebx), %ecx
    movl %edi, %eax
    call *%ecx
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     fork_child
// Description:  Fork this module as a child above our own priority; with the higher priority it
//               runs (and goes to sleep) at once.
// Parameter:    EAX                              offset of its parameter string from "base"
//               EDI                              work area
// Return:       EAX - error code; EBP - child process ID; ECX destroyed
//-------------------------------------------------------------------------------------------------
fork_child:
    pushl %eax
    movl $Q9_SVC_FORK, %eax
    call clear_block
    popl %eax
    leal (%esi, %eax), %eax
    movl %eax, Q9X_FORK_PARAMS(%edi)
    movl $2, Q9X_FORK_PARSIZE(%edi)
    movl W_PRIO(%edi), %eax
    addl $PRIO_STEP, %eax
    movl %eax, Q9X_FORK_PRIORITY(%edi)  /* u16 priority, u16 paths 0 */
    leal (mod_name - base)(%esi), %eax
    movl %eax, Q9X_FORK_NAME(%edi)
    movl %edi, %eax
    int $Q9X_SVC_VECTOR
    movl Q9X_FORK_PROCID(%edi), %ebp
    movl Q9X_PB_ERROR(%edi), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     report_line
// Description:  Print a report line: the template with a value as two hex digits.
// Parameter:    EDX                              offset of the template from "base"
//               ECX                              value (low byte shown)
//               EDI                              work area
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
report_line:
    pushl %ebx
    movl %ecx, %ebx
    leal (%esi, %edx), %edx
    xorl %ecx, %ecx
rl_copy:
    movb (%edx, %ecx), %al
    movb %al, W_LINE(%edi, %ecx)
    incl %ecx
    cmpl $TXT_LEN, %ecx
    jb rl_copy
    movl %ebx, %eax
    shrl $4, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, W_LINE + MSG_DIGITS(%edi)
    andl $15, %ebx
    movb (hex - base)(%esi, %ebx), %al
    movb %al, W_LINE + MSG_DIGITS + 1(%edi)
    leal W_LINE(%edi), %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %edx, $TXT_LEN, $0, $0
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     run_wake
// Description:  Runs "entry" and "int": the sleeping child is woken by operation 11, which we call
//               through the entry; it must see the end mark.
// Parameter:    ECX                              0: nested Q$Send through the entry, 1: with
//                                                INT 0xFF
//               EDX                              offset of the report line from "base"
//               EDI                              work area
// Return:       EAX - 0 when the run passed, 1 otherwise
//-------------------------------------------------------------------------------------------------
run_wake:
    pushl %ebp
    pushl %ebx
    pushl %edx                          /* report line */
    pushl %ecx                          /* kind of nested call */
    movl $(par_wake - base), %eax
    call fork_child
    popl %ecx
    movl %eax, %ebx                     /* EBX: non-zero = failed */
    movl $0xFF, %edx                    /* shown without a child */
    testl %ebx, %ebx
    jnz rw_report

    movl $TEST_SERVICE, %eax
    pushl %ecx
    call clear_block
    popl %ecx
    movl $OP_WAKE_MARK, Q9X_PB_P0(%edi)
    movl %ebp, Q9X_PB_P1(%edi)
    movl %ecx, Q9X_PB_P2(%edi)
    call entry_call
    orl %eax, %ebx

    // the child ends with 0x10 + the end mark it saw
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    orl %eax, %ebx
    cmpl %ebp, %edx
    je rw_child
    orl $1, %ebx
rw_child:
    leal -CHILD_BASE(%ecx), %edx        /* mark seen by the child */
    cmpl $1, %edx
    je rw_report
    orl $1, %ebx
rw_report:
    movl %edx, %ecx
    popl %edx
    call report_line
    xorl %eax, %eax
    testl %ebx, %ebx
    setnz %al
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     run_kill
// Description:  Run "kill": the child sleeps inside Q$Sleep, entered through the entry; the kill
//               must wait until it is back in its own code, where it sets the end mark to 1.
// Parameter:    EDI                              work area
// Return:       EAX - 0 when the run passed, 1 otherwise
//-------------------------------------------------------------------------------------------------
run_kill:
    pushl %ebp
    pushl %ebx
    Q9X_SVC TEST_SERVICE, $OP_SET_MARK, $0, $0, $0
    movl %eax, %ebx                     /* EBX: non-zero = failed */
    movl $(par_kill - base), %eax
    call fork_child
    orl %eax, %ebx
    movl $0xFF, %ecx                    /* shown without a child */
    jnz rk_report
    Q9X_SVC Q9_SVC_SEND, %ebp, $SIG_KILL, $0, $0
    orl %eax, %ebx
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    orl %eax, %ebx
    cmpl %ebp, %edx
    jne rk_failed
    cmpl $ERR_PRCABT, %ecx
    je rk_mark
rk_failed:
    orl $1, %ebx
rk_mark:
    Q9X_SVC TEST_SERVICE, $OP_MARK, $0, $0, $0
    orl %eax, %ebx
    movl %edx, %ecx
    cmpl $1, %edx
    je rk_report
    orl $1, %ebx
rk_report:
    movl $(txt_kill - base), %edx
    call report_line
    xorl %eax, %eax
    testl %ebx, %ebx
    setnz %al
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry. Parameter "c": child of the runs "entry" and "int" - sleep until
//               woken, ask for the end mark and end with 0x10 + mark. Parameter "k": child of the
//               run "kill" - sleep through the entry (interrupts off, so no clock tick comes
//               before the mark), then set the mark to 1; the kill ends it there. Otherwise run
//               all three runs.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit.
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl %eax, %ebp
    call base
base:
    popl %esi
    subl $W_SIZE, %esp
    movl %esp, %edi
    cmpl $0, Q9X_FP_PARSIZE(%ebp)
    je parent
    movl Q9X_FP_PARAMS(%ebp), %edx
    cmpb $'c', (%edx)
    je child_wake
    cmpb $'k', (%edx)
    je child_kill

parent:
    movzwl Q9X_FP_PRIORITY(%ebp), %eax
    movl %eax, W_PRIO(%edi)
    xorl %ecx, %ecx                     /* nested call through the entry */
    movl $(txt_entry - base), %edx
    call run_wake
    movl %eax, %ebp
    movl $1, %ecx                       /* nested call with INT 0xFF */
    movl $(txt_int - base), %edx
    call run_wake
    addl %eax, %eax
    orl %eax, %ebp
    call run_kill
    shll $2, %eax
    orl %eax, %ebp
    Q9X_EXIT %ebp

child_wake:
    Q9X_SVC Q9_SVC_SLEEP, $0, $0, $0, $0
    Q9X_SVC TEST_SERVICE, $OP_MARK, $0, $0, $0
    leal CHILD_BASE(%edx), %ebx
    Q9X_EXIT %ebx

child_kill:
    cli
    movl $Q9_SVC_SLEEP, %eax            /* ticks 0: until a signal */
    call clear_block
    call entry_call
    Q9X_SVC TEST_SERVICE, $OP_SET_MARK, $1, $0, $0
    Q9X_EXIT $KILL_LOST                 /* not reached: the kill ends it above */

mod_end:
