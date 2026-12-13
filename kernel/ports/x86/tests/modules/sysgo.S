//-------------------------------------------------------------------------------------------------
// File:         sysgo.S
//
// Description:  Test start-up module "sysgo": first process of the boot test (user state).
//               Exercises fork, wait, exit status, system memory, error returns and signals.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| Q$Chkmem with a real block: own stack yes, kernel image no             | afoe
// 26-11-27| 0.12| Step 10a: q9nopre, system state is not preempted                       | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 3, 0, 4096, trap_uninit - mod_start

mod_name:
    .asciz "sysgo"
name_child:
    .asciz "q9child"
name_crash:
    .asciz "q9crash"
name_priv:
    .asciz "q9priv"
name_super:
    .asciz "q9super"
name_nopre:
    .asciz "q9nopre"
name_sig:
    .asciz "q9sig"
name_lock:
    .asciz "q9lock"
name_klock:
    .asciz "q9klock"
name_ilock:
    .asciz "q9ilock"
name_event:
    .asciz "q9event"
name_evt:
    .asciz "q9evt"
name_io:
    .asciz "q9io"
name_sub:
    .asciz "q9sub"
name_chain:
    .asciz "q9chain"
name_path:
    .asciz "/q9sub/rest"
name_dat:
    .asciz "q9dat"
name_trap:
    .asciz "q9trap"
name_usem:
    .asciz "q9usem"
name_thread:
    .asciz "q9thread"
name_dbgt:
    .asciz "q9dbgt"
md_dir:
    .asciz "q9md"
md_sub:
    .asciz "q9md/sub"
md_abs:
    .asciz "/q9md"
md_root:
    .asciz "/"
md_bad:
    .asciz "nope/x"
md_absmod:
    .asciz "/q9event"
md_relmod:
    .asciz "q9md/q9event"
name_pattern:
    .ascii "Q9S*"
    .equ NAME_PATTERN_LEN, . - name_pattern
name_nomatch:
    .ascii "x*"
name_missing:
    .asciz "nosuchmod"
msg_start:
    .ascii "sysgo: start\n"
    .equ MSG_START_LEN, . - msg_start
msg_waited:
    .ascii "sysgo: children collected\n"
    .equ MSG_WAITED_LEN, . - msg_waited
msg_done:
    .ascii "sysgo: done\n"
    .equ MSG_DONE_LEN, . - msg_done
msg_error:
    .ascii "sysgo: ERROR\n"
    .equ MSG_ERROR_LEN, . - msg_error

/* Sum of the exit statuses of the five children: q9crash is killed by
 * trap 6 (0x106), q9priv by trap 13 (0x10D), the others return 0. */
    .equ STATUS_SUM, 0x106 + 0x10D

/* Test lock in q9sysmod (service 0xE0, selected by parameter word 0). */
    .equ LOCK_SERVICE, 0xE0
    .equ LOCK_ACQUIRE, 2
    .equ LOCK_RELEASE, 3
    .equ LOCK_QUERY, 4
    .equ KLOCK_ACQUIRE, 5               /* kernel lock: 5, 6, 7 */
    .equ ILOCK_ACQUIRE, 8               /* same, by INT 0xFF: 8, 9, 10 */

/* Stack area of the event checks: block, then the EV_INFO buffer. */
    .equ EV_BLOCK_AREA, 40
    .equ EV_INFO_SIZE, 28
    .equ EV_AREA, EV_BLOCK_AREA + EV_INFO_SIZE
    .equ USEMA_FORK, 40                 /* usema_checks: fork block offset */
    .equ USEMA_AREA, 80
    .equ NC_AREA, 40                    /* block area of name_checks */
    .equ KERNEL_IMAGE, 0x00100000       /* start of the kernel image (1 MiB) */
    .equ ERR_BPADDR, 0xD2               /* QErr$BPAddr: bad address */
    .equ IC_BUF, 64                     /* info_checks: block at 0, */
    .equ IC_BUF2, 160                   /* a 96-byte and an 80-byte buffer */
    .equ IC_AREA, 240
    .equ ALARM_SIZE, 26                 /* Q$Alarm block from user state */
    .equ IC_STRAP, 24                   /* alarm_checks: Q$Strap table */
    .equ PC_COUNT, 40                   /* proc_checks: signal counter after */
    .equ PC_AREA, 44                    /* the 40-byte block */
    .equ PC_SLINKM_SIZE, 26             /* Q$Slinkm block */
    .equ DC_REGS, 64                    /* dbg_checks: block at 0, register */
    .equ DC_BPL, 128                    /* buffer, breakpoint list */
    .equ DC_AREA, 136
    .equ DC_DFORK_SIZE, 48
    .equ DC_DATTACH_SIZE, 24
    .equ R_EAX, 36                      /* register buffer (frame layout) */
    .equ R_EIP, 44

/* Offsets in the system globals used by the Q$Getsys/Q$Setsys checks. */
    .equ OG_MAX_AGE, 0x2C
    .equ OG_TICKS_SEC, 0x4A

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     fork
// Description:  Fork a module with inherited priority (Q$Fork block: priority and path count 0,
//               name in parameter word 2).
// Parameter:    EDI                              module name
// Return:       EAX - error code (flags set by TEST), ECX - child process ID
//-------------------------------------------------------------------------------------------------
fork:
    Q9X_SVC Q9_SVC_FORK, $0, $0, %edi, $0
    testl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     sysvar
// Description:  Q$Getsys or Q$Setsys with its 24-byte block (the value field is a union, so it
//               does not fit the generic block of Q9X_SVC).
// Parameter:    ECX                              function code
//               EDX                              offset in the globals
//               EDI                              size,
//               EAX                              value to write (Q$Setsys), 0 for Q$Getsys
// Return:       EAX - error code, EDX - value field after the call; ECX destroyed
//-------------------------------------------------------------------------------------------------
sysvar:
    subl $Q9X_SYSVAR_BLOCK, %esp
    movw %cx, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $Q9X_SYSVAR_BLOCK, Q9X_PB_PARAMSIZE(%esp)
    movl %edx, Q9X_SYSVAR_OFFSET(%esp)
    movl %edi, Q9X_SYSVAR_SIZE(%esp)
    movl %eax, Q9X_SYSVAR_VALUE(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    movl Q9X_SYSVAR_VALUE(%esp), %edx
    addl $Q9X_SYSVAR_BLOCK, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     lock_waiters
// Description:  Ask q9sysmod for the state of a test lock.
// Parameter:    EBX                              acquire operation of the lock (query = acquire +
//                                                2)
// Return:       EAX - error code, EDX - number of waiters, ECX - owner process ID
//-------------------------------------------------------------------------------------------------
lock_waiters:
    leal 2(%ebx), %eax
    Q9X_SVC LOCK_SERVICE, %eax, $0, $0, $0
    ret

//-------------------------------------------------------------------------------------------------
// Function:     lock_release
// Description:  Release a test lock (operation acquire + 1); EAX = error code.
// Parameter:    void                             no parameter
// Return:       EAX = error code
//-------------------------------------------------------------------------------------------------
lock_release:
    leal 1(%ebx), %eax
    Q9X_SVC LOCK_SERVICE, %eax, $0, $0, $0
    ret

//-------------------------------------------------------------------------------------------------
// Function:     lock_child
// Description:  Fork the waiter module for a lock (q9lock or q9klock) while sysgo holds the lock
//               and give it time to block in system state; then exactly one waiter must be queued.
// Parameter:    EBX                              acquire operation of the lock
//               ESI                              run address of "base"
// Return:       EAX - 0 when the child waits, otherwise non-zero; EBP - child process ID
//-------------------------------------------------------------------------------------------------
lock_child:
    leal (name_lock - base)(%esi), %edi
    cmpl $LOCK_ACQUIRE, %ebx
    je lock_child_fork
    leal (name_klock - base)(%esi), %edi
    cmpl $KLOCK_ACQUIRE, %ebx
    je lock_child_fork
    leal (name_ilock - base)(%esi), %edi
lock_child_fork:
    call fork
    jnz lock_child_done
    movl %ecx, %ebp
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0
    call lock_waiters
    testl %eax, %eax
    jnz lock_child_done
    xorl $1, %edx                       /* 0 when one waiter is queued */
    movl %edx, %eax
lock_child_done:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     lock_scenario
// Description:  Blocking in system state with one kind of lock: sysgo holds it while a child waits
//               inside the service; (a) the release hands it over, (b) a signal ends the wait (the
//               intercept runs afterwards), (c) a kill ends the child once the service returned.
//               Afterwards no waiter is left and the lock is free again.
// Parameter:    EBX                              acquire operation (2: q9sysmod's own lock, 5:
//                                                kernel lock)
//               ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBP destroyed
//-------------------------------------------------------------------------------------------------
lock_scenario:
    Q9X_SVC LOCK_SERVICE, %ebx, $0, $0, $0
    testl %eax, %eax
    jnz ls_fail
    call lock_child                     /* (a) hand-over */
    testl %eax, %eax
    jnz ls_fail
    call lock_release
    testl %eax, %eax
    jnz ls_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz ls_fail
    cmpl %ebp, %edx
    jne ls_fail
    cmpl $0x10, %ecx                    /* got the lock, no signal */
    jne ls_fail

    Q9X_SVC LOCK_SERVICE, %ebx, $0, $0, $0
    testl %eax, %eax
    jnz ls_fail
    call lock_child                     /* (b) signal */
    testl %eax, %eax
    jnz ls_fail
    Q9X_SVC Q9_SVC_SEND, %ebp, $3, $0, $0
    testl %eax, %eax
    jnz ls_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz ls_fail
    cmpl %ebp, %edx
    jne ls_fail
    cmpl $0x23, %ecx                    /* lock lost, signal 3 seen */
    jne ls_fail

    call lock_child                     /* (c) kill */
    testl %eax, %eax
    jnz ls_fail
    Q9X_SVC Q9_SVC_SEND, %ebp, $0, $0, $0
    testl %eax, %eax
    jnz ls_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz ls_fail
    cmpl %ebp, %edx
    jne ls_fail
    cmpl $0xE4, %ecx
    jne ls_fail

    call lock_waiters                   /* nobody waits any more */
    testl %edx, %edx
    jnz ls_fail
    call lock_release
    testl %eax, %eax
    jnz ls_fail
    call lock_waiters                   /* and the lock is free */
    testl %ecx, %ecx
    jnz ls_fail
    xorl %eax, %eax
    ret
ls_fail:
    movl $1, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     name_checks
// Description:  Q$Prsnam on "/q9sub/rest" (length 5, delimiter '/', element after the slash);
//               Q$Cmpnam "Q9S*" matches "q9sub" (any case), "x*" does not (QErr$Differ); Q$Link
//               accepts the path name; Q$Slink links q9sub to slot 3 (a second time: 0xB3), its
//               entry works on the data pointer it got, and an empty name frees the slot again.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise;
//                                                EBX, EBP destroyed
//-------------------------------------------------------------------------------------------------
name_checks:
    pushl %edi
    subl $NC_AREA, %esp
    movl %esp, %ebx

    /* Q$Prsnam */
    leal (name_path - base)(%esi), %ebp
    movl %ebp, Q9X_PRSNAM_NAME(%ebx)
    movl $Q9_SVC_PRSNAM, %eax
    movl $Q9X_PRSNAM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz nc_fail
    cmpl $5, Q9X_PRSNAM_LENGTH(%ebx)
    jne nc_fail
    cmpb $'/', Q9X_PRSNAM_DELIM(%ebx)
    jne nc_fail
    incl %ebp                           /* after the leading slash */
    cmpl %ebp, Q9X_PRSNAM_UPDATED(%ebx)
    jne nc_fail

    /* Q$Cmpnam: pattern length counts, the name ends with NUL. */
    movl $NAME_PATTERN_LEN, Q9X_CMPNAM_LENGTH(%ebx)
    leal (name_sub - base)(%esi), %edx
    movl %edx, Q9X_CMPNAM_STRING(%ebx)
    leal (name_pattern - base)(%esi), %edx
    movl %edx, Q9X_CMPNAM_PATTERN(%ebx)
    movl $Q9_SVC_CMPNAM, %eax
    movl $28, %edx
    call blockcall
    testl %eax, %eax
    jnz nc_fail
    movl $2, Q9X_CMPNAM_LENGTH(%ebx)
    leal (name_nomatch - base)(%esi), %edx
    movl %edx, Q9X_CMPNAM_PATTERN(%ebx)
    movl $Q9_SVC_CMPNAM, %eax
    movl $28, %edx
    call blockcall
    cmpl $0xA5, %eax
    jne nc_fail

    /* Q$Link with a path name takes its first element (as IOMan relies
     * on for "/r0/..."), then Q$Unlink. */
    leal (name_path - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz nc_fail
    movl %ecx, %edx                     /* module header */
    Q9X_SVC Q9_SVC_UNLINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz nc_fail

    /* Q$Slink */
    movw $3, Q9X_SLINK_NUMBER(%ebx)
    leal (name_sub - base)(%esi), %edx
    movl %edx, Q9X_SLINK_NAME(%ebx)
    movl $Q9_SVC_SLINK, %eax
    movl $Q9X_SLINK_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz nc_fail
    movl Q9X_SLINK_HEAD(%ebx), %edx
    addl 0x24(%edx), %edx               /* module + exec offset */
    cmpl %edx, Q9X_SLINK_EXEC(%ebx)
    jne nc_fail
    pushl %ebx
    movl Q9X_SLINK_EXEC(%ebx), %eax
    movl Q9X_SLINK_DATA(%ebx), %ebx
    call *%eax                          /* library entry */
    movl (%ebx), %edx
    popl %ebx
    cmpl $0x5A, %eax
    jne nc_fail
    cmpl $0x5A, %edx
    jne nc_fail
    movl $Q9_SVC_SLINK, %eax             /* slot 3 is in use now */
    movl $Q9X_SLINK_SIZE, %edx
    call blockcall
    cmpl $0xB3, %eax
    jne nc_fail
    movl $0, Q9X_SLINK_NAME(%ebx)       /* free it */
    movl $Q9_SVC_SLINK, %eax
    movl $Q9X_SLINK_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz nc_fail

    xorl %eax, %eax
    jmp nc_done
nc_fail:
    movl $1, %eax
nc_done:
    addl $NC_AREA, %esp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     info_checks
// Description:  Services used by utilities and the shell: Q$Forkm runs q9io from its module
//               address (status 0xD0 without an I/O manager), refuses the subroutine library q9sub
//               (QErr$NEMod) and an address without a module (QErr$MNF); Q$Modaddr finds the
//               module behind an address; Q$Unload drops a link by name; Q$Gprdbt copies the
//               process table; Q$Gprdsc copies our descriptor (edition 2: type 1 and 2; edition 1:
//               the older combined record) and refuses an unknown ID; Q$Gblkmp reports free
//               memory; Q$Getmdp and Q$Gmoddr show the module directory in the Q9 layout; Q$Suser,
//               Q$Sysid; Q$Cctl accepts only its 0x18-byte block from user state; Q$Datmod creates
//               a data module, Q$Setcrc gives it a valid CRC; Q$Sema without waiting.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBX, EBP destroyed
//-------------------------------------------------------------------------------------------------
info_checks:
    pushl %edi
    subl $IC_AREA, %esp
    movl %esp, %ebx

    /* Q$Forkm with q9io, Q$Modaddr inside it. */
    leal (name_io - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    movl %ecx, %edi                     /* module header */
    Q9X_SVC Q9_SVC_FORKM, $0, $0, %edi, $0
    testl %eax, %eax
    jnz ic_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    cmpl $0xD0, %ecx
    jne ic_fail
    leal 0x30(%edi), %edx
    Q9X_SVC Q9_SVC_MODADDR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    cmpl %edi, %ecx
    jne ic_fail
    Q9X_SVC Q9_SVC_UNLINK, %edi, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    Q9X_SVC Q9_SVC_MODADDR, $4, $0, $0, $0
    cmpl $0xDD, %eax
    jne ic_fail
    Q9X_SVC Q9_SVC_FORKM, $0, $0, $4, $0
    cmpl $0xDD, %eax
    jne ic_fail

    /* Q$Forkm refuses a library; Q$Unload drops the link by name. */
    leal (name_sub - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    Q9X_SVC Q9_SVC_FORKM, $0, $0, %ecx, $0
    cmpl $0xEA, %eax
    jne ic_fail
    leal (name_sub - base)(%esi), %edx
    Q9X_SVC Q9_SVC_UNLOAD, %edx, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    leal (name_missing - base)(%esi), %edx
    Q9X_SVC Q9_SVC_UNLOAD, %edx, $0, $0, $0
    cmpl $0xDD, %eax
    jne ic_fail
    leal (name_missing - base)(%esi), %edx  /* Q$Load needs the I/O manager */
    Q9X_SVC Q9_SVC_LOAD, %edx, $0, $0, $0
    cmpl $0xD0, %eax
    jne ic_fail

    /* Q$Gprdbt: table size and the descriptor of process 2 (sysgo). */
    leal IC_BUF(%ebx), %edi
    Q9X_SVC Q9_SVC_GPRDBT, %edi, $12, $0, $0
    testl %eax, %eax
    jnz ic_fail
    cmpl $12, %ecx
    jne ic_fail
    cmpl $0, (%edi)
    je ic_fail
    cmpl $0, 8(%edi)
    je ic_fail

    /* Q$Gprdsc on our own process. */
    Q9X_SVC Q9_SVC_ID, $0, $0, $0, $0
    movl %edx, %ebp                     /* own process ID */
    Q9X_SVCE Q9_SVC_GPRDSC, 2, %ebp, %edi, $0x30, $1
    testl %eax, %eax
    jnz ic_fail
    cmpl %ebp, 4(%edi)                  /* descriptor: ID */
    jne ic_fail
    cmpl $'*', 0x28(%edi)               /* queue: running */
    jne ic_fail
    Q9X_SVCE Q9_SVC_GPRDSC, 2, %ebp, %edi, $8, $2
    testl %eax, %eax
    jnz ic_fail
    cmpl %ebp, 4(%edi)                  /* process data: main ID */
    jne ic_fail
    Q9X_SVCE Q9_SVC_GPRDSC, 1, %ebp, %edi, $0x38, $0
    testl %eax, %eax
    jnz ic_fail
    cmpl %ebp, 4(%edi)                  /* edition 1 record: ID, */
    jne ic_fail
    cmpl $'*', 0x34(%edi)               /* queue, */
    jne ic_fail
    cmpl $0, 0x20(%edi)                 /* primary module */
    je ic_fail
    Q9X_SVCE Q9_SVC_GPRDSC, 2, $999, %edi, $8, $1
    cmpl $0xE0, %eax
    jne ic_fail

    /* Q$Gblkmp with room for two entries. */
    movl $0, Q9X_GBLKMP_START(%ebx)
    movl %edi, Q9X_GBLKMP_BUFFER(%ebx)
    movl $16, Q9X_GBLKMP_SIZE(%ebx)
    movl $Q9_SVC_GBLKMP, %eax
    movl $40, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    cmpl $16, Q9X_GBLKMP_MIN(%ebx)
    jne ic_fail
    cmpl $0, Q9X_GBLKMP_SEGS(%ebx)
    je ic_fail
    movl Q9X_GBLKMP_FREE(%ebx), %eax
    testl %eax, %eax
    jz ic_fail
    cmpl %eax, Q9X_GBLKMP_TOTAL(%ebx)
    jb ic_fail
    cmpl $0, (%edi)                     /* first free block */
    je ic_fail

    /* Q$Getmdp: execution and data directory are the root "/". */
    leal IC_BUF2(%ebx), %edx
    Q9X_SVC Q9_SVC_GETMDP, %edi, %edx, $0, $0
    testl %eax, %eax
    jnz ic_fail
    cmpw $0x002F, (%edi)
    jne ic_fail
    cmpw $0x002F, IC_BUF2(%ebx)
    jne ic_fail

    /* Q$Gmoddr: room for one node gives the first module by name
     * ("init") in the Q9 layout; less room gives none. */
    Q9X_SVC Q9_SVC_GMODDR, %edi, $0x60, $0, $0
    testl %eax, %eax
    jnz ic_fail
    cmpl $0x60, %ecx
    jne ic_fail
    movl (%edi), %edx                   /* node: name */
    cmpl $0x74696E69, (%edx)            /* "init" */
    jne ic_fail
    movl 0x0C(%edi), %edx               /* node: module header */
    cmpw $0x4AFC, (%edx)
    jne ic_fail
    Q9X_SVC Q9_SVC_GMODDR, %edi, $0x5F, $0, $0
    testl %eax, %eax
    jnz ic_fail
    testl %ecx, %ecx
    jnz ic_fail

    /* Q$Suser (superuser stays superuser), Q$Sysid. */
    Q9X_SVC Q9_SVC_SUSER, $0, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    movl %edi, Q9X_SYSID_IDENT(%ebx)
    leal IC_BUF2(%ebx), %edx
    movl %edx, Q9X_SYSID_COPYRIGHT(%ebx)
    movl $0, Q9X_SYSID_EXTRA(%ebx)
    movl $Q9_SVC_SYSID, %eax
    movl $0x38, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    cmpl $0x4F2D3951, (%edi)            /* "Q9-O" */
    jne ic_fail
    cmpl $0x3638782F, 5(%edi)          /* "/x86" */
    jne ic_fail
    cmpl $80386, Q9X_SYSID_MPU(%ebx)
    jne ic_fail

    /* Q$Cctl: 0x18-byte block accepted, any other size refused. */
    movl $0, Q9X_CCTL_CONTROL(%ebx)
    movl $0, Q9X_CCTL_ADDR(%ebx)
    movl $0, Q9X_CCTL_SIZE(%ebx)
    movl $Q9_SVC_CCTL, %eax
    movl $Q9X_CCTL_USER_BLOCK, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    Q9X_SVC Q9_SVC_CCTL, $0, $0, $0, $0
    cmpl $0xE1, %eax
    jne ic_fail

    /* Q$Datmod: a data module "q9dat" with 100 zeroed bytes behind the
     * name; the same name again is QErr$KwnMod; Q$Unlink removes it. */
    leal (name_dat - base)(%esi), %edx
    movl %edx, Q9X_DATMOD_NAME(%ebx)
    movl $100, Q9X_DATMOD_SIZE(%ebx)
    movw $0x8000, Q9X_DATMOD_ATTREV(%ebx)
    movw $0x0333, Q9X_DATMOD_PERM(%ebx)
    movl $Q9_SVC_DATMOD, %eax
    movl $34, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    movl Q9X_DATMOD_HEAD(%ebx), %edi
    cmpw $0x4AFC, (%edi)
    jne ic_fail
    cmpw $0x0400, Q9X_DATMOD_TYLAN(%ebx)
    jne ic_fail
    leal 0x60(%edi), %edx               /* (5 + 0x5C) & ~3 */
    cmpl %edx, Q9X_DATMOD_EXEC(%ebx)
    jne ic_fail
    cmpl $0, 0x60(%edi)
    jne ic_fail
    cmpl $0x58, 0x0C(%edi)              /* name offset */
    jne ic_fail
    movl $Q9_SVC_DATMOD, %eax
    movl $34, %edx
    call blockcall
    cmpl $0xE7, %eax
    jne ic_fail
    /* Q$Setcrc on it: then the CRC over the whole module is 0x800FE3. */
    movl %edi, Q9X_SETCRC_HEAD(%ebx)
    movl $Q9_SVC_SETCRC, %eax
    movl $16, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    movl %edi, Q9X_CRC_START(%ebx)
    movl 4(%edi), %edx                  /* module size */
    movl %edx, Q9X_CRC_COUNT(%ebx)
    movl $0xFFFFFF, Q9X_CRC_ACCUM(%ebx)
    movl $Q9_SVC_CRC, %eax
    movl $24, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    cmpl $0x800FE3, Q9X_CRC_ACCUM(%ebx)
    jne ic_fail
    Q9X_SVC Q9_SVC_UNLINK, %edi, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    leal (name_dat - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    cmpl $0xDD, %eax
    jne ic_fail
    leal (name_path - base)(%esi), %edx /* a path is refused */
    movl %edx, Q9X_DATMOD_NAME(%ebx)
    movl $Q9_SVC_DATMOD, %eax
    movl $34, %edx
    call blockcall
    cmpl $0xEB, %eax
    jne ic_fail

    /* Q$Sema on a record in IC_BUF2: an uninitialised record is refused
     * (0xAB); after init P on a free semaphore and V return at once;
     * counting mode: try takes it, a second try reports it busy, V frees
     * it, another V would make the use count negative (QErr$Param). */
    leal IC_BUF2(%ebx), %edi
    movl $0, 0x20(%edi)                 /* no sync code */
    movl %edi, Q9X_SEMA_ADDR(%ebx)
    movl $1, Q9X_SEMA_OP(%ebx)
    call semacall
    cmpl $0xAB, %eax
    jne ic_fail
    movl $3, Q9X_SEMA_OP(%ebx)          /* init */
    call semacall
    testl %eax, %eax
    jnz ic_fail
    cmpl $8, 0x1C(%edi)                 /* flags after init */
    jne ic_fail
    movl $1, Q9X_SEMA_OP(%ebx)          /* P: free, no wait */
    call semacall
    testl %eax, %eax
    jnz ic_fail
    movl $2, Q9X_SEMA_OP(%ebx)          /* V: nobody waits */
    call semacall
    testl %eax, %eax
    jnz ic_fail
    orl $2, 0x1C(%edi)                  /* counting mode */
    movl $4, Q9X_SEMA_OP(%ebx)
    call semacall
    testl %eax, %eax
    jnz ic_fail
    cmpl $1, (%edi)                     /* value: taken */
    jne ic_fail
    call semacall
    cmpl $0x70001, %eax                 /* busy */
    jne ic_fail
    movl $2, Q9X_SEMA_OP(%ebx)
    call semacall
    testl %eax, %eax
    jnz ic_fail
    cmpl $0, (%edi)
    jne ic_fail
    call semacall                       /* use count would be -1 */
    cmpl $0xE1, %eax
    jne ic_fail
    movl $9, Q9X_SEMA_OP(%ebx)          /* unknown operation */
    call semacall
    cmpl $0xE1, %eax
    jne ic_fail

    /* Q$Sprior: our own priority becomes 77 (Q$Id shows it) and goes
     * back to what it was; an unknown process is refused. */
    movl $Q9_SVC_ID, %eax
    movl $24, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    movzwl Q9X_ID_PRIORITY(%ebx), %edi  /* priority so far */
    movl %ebp, Q9X_SPRIOR_ID(%ebx)
    movw $77, Q9X_SPRIOR_PRIORITY(%ebx)
    movl $Q9_SVC_SPRIOR, %eax
    movl $18, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    movl $Q9_SVC_ID, %eax
    movl $24, %edx
    call blockcall
    cmpw $77, Q9X_ID_PRIORITY(%ebx)
    jne ic_fail
    movl %ebp, Q9X_SPRIOR_ID(%ebx)
    movw %di, Q9X_SPRIOR_PRIORITY(%ebx)
    movl $Q9_SVC_SPRIOR, %eax
    movl $18, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    movl $999, Q9X_SPRIOR_ID(%ebx)
    movl $Q9_SVC_SPRIOR, %eax
    movl $18, %edx
    call blockcall
    cmpl $0xE0, %eax
    jne ic_fail

    /* Trap handlers. A call of the unlinked trap 5 enters our own
     * "uninitialised trap" entry (EAX 0x55AA from there). After Q$Tlink
     * with q9trap the call returns 0x1000 (set by its init routine) +
     * EAX + function number; linking the trap again and a trap number
     * above 15 are refused; an empty name releases the trap. */
    xorl %eax, %eax
    int $Q9X_TRAP_VECTOR
    .word 5, 3
    cmpl $0x55AA, %eax
    jne ic_fail
    call tlink_q9trap
    testl %eax, %eax
    jnz ic_fail
    movl Q9X_TLINK_HEAD(%ebx), %edx
    cmpw $0x4AFC, (%edx)
    jne ic_fail
    movl $7, %eax
    int $Q9X_TRAP_VECTOR
    .word 5, 3
    cmpl $0x100A, %eax
    jne ic_fail
    call tlink_q9trap
    cmpl $0xE3, %eax
    jne ic_fail
    xorl %eax, %eax
    int $Q9X_TRAP_VECTOR
    .word 16, 0
    cmpl $0xE3, %eax
    jne ic_fail
    movw $5, Q9X_TLINK_TRAP(%ebx)
    movl $0, Q9X_TLINK_NAME(%ebx)       /* release */
    movl $Q9_SVC_TLINK, %eax
    movl $34, %edx
    call blockcall
    testl %eax, %eax
    jnz ic_fail
    xorl %eax, %eax
    int $Q9X_TRAP_VECTOR
    .word 5, 3
    cmpl $0x55AA, %eax
    jne ic_fail
    Q9X_SVC Q9_SVC_PERMIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail

    /* Service 93: wait for one given child (q9io, which ends with 0xD0
     * without an I/O manager) while other children still run; a process
     * that is no child and an unknown operation are refused. Q$Aproc on
     * ourselves and on an unknown process is refused too. */
    leal (name_io - base)(%esi), %edi
    Q9X_SVC Q9_SVC_FORK, $0, $0, %edi, $0
    testl %eax, %eax
    jnz ic_fail
    movl %ecx, %edi                     /* child ID */
    Q9X_SVC Q9_SVC_WAITPID, %edi, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail
    cmpl %edi, %edx
    jne ic_fail
    cmpl $0xD0, %ecx
    jne ic_fail
    Q9X_SVC Q9_SVC_WAITPID, $999, $0, $0, $0
    cmpl $0xE0, %eax
    jne ic_fail
    Q9X_SVC Q9_SVC_WAITPID, $1, $0, $0, $5
    cmpl $0xE1, %eax
    jne ic_fail
    Q9X_SVC Q9_SVC_ID, $0, $0, $0, $0
    Q9X_SVC Q9_SVC_APROC, %edx, $0, $0, $0
    cmpl $0xE0, %eax
    jne ic_fail
    Q9X_SVC Q9_SVC_APROC, $999, $0, $0, $0
    cmpl $0xE0, %eax
    jne ic_fail
    Q9X_SVC Q9_SVC_PROTECT, $0, $0, $0, $0
    testl %eax, %eax
    jnz ic_fail

    xorl %eax, %eax
    jmp ic_done
ic_fail:
    movl $1, %eax
ic_done:
    addl $IC_AREA, %esp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     alarm_checks
// Description:  Q$Alarm: a one-shot alarm with the wake-up signal ends a sleep without time limit;
//               a cyclic alarm is deleted (deleting it again is refused); a cycle of 0 and an
//               unknown operation are refused.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBX destroyed
//-------------------------------------------------------------------------------------------------
alarm_checks:
    subl $NC_AREA, %esp
    movl %esp, %ebx

    movl $0, Q9X_ALARM_ID(%ebx)         /* wake-up after 5 ticks */
    movw $1, Q9X_ALARM_CODE(%ebx)
    movl $5, Q9X_ALARM_TIME(%ebx)
    movl $1, Q9X_ALARM_SIGNAL(%ebx)
    movl $Q9_SVC_ALARM, %eax
    movl $ALARM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail
    cmpl $0, Q9X_ALARM_ID(%ebx)
    je ac_fail
    Q9X_SVC Q9_SVC_SLEEP, $0, $0, $0, $0 /* until the alarm wakes us */
    testl %eax, %eax
    jnz ac_fail

    /* A wake-up signal sent to ourselves while we run is kept as a mark:
     * the next sleep without time limit returns at once (otherwise this
     * test would hang). */
    Q9X_SVC Q9_SVC_ID, $0, $0, $0, $0
    Q9X_SVC Q9_SVC_SEND, %edx, $1, $0, $0
    testl %eax, %eax
    jnz ac_fail
    Q9X_SVC Q9_SVC_SLEEP, $0, $0, $0, $0
    testl %eax, %eax
    jnz ac_fail

    movw $2, Q9X_ALARM_CODE(%ebx)       /* cyclic, then delete it */
    movl $10, Q9X_ALARM_TIME(%ebx)
    movl $Q9_SVC_ALARM, %eax
    movl $ALARM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail
    movw $0, Q9X_ALARM_CODE(%ebx)
    movl $Q9_SVC_ALARM, %eax
    movl $ALARM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail
    movl $Q9_SVC_ALARM, %eax             /* gone: QErr$Param */
    movl $ALARM_SIZE, %edx
    call blockcall
    cmpl $0xE1, %eax
    jne ac_fail

    movw $2, Q9X_ALARM_CODE(%ebx)       /* cycle 0: QErr$Param */
    movl $0, Q9X_ALARM_TIME(%ebx)
    movl $Q9_SVC_ALARM, %eax
    movl $ALARM_SIZE, %edx
    call blockcall
    cmpl $0xE1, %eax
    jne ac_fail
    movw $9, Q9X_ALARM_CODE(%ebx)       /* unknown operation */
    movl $Q9_SVC_ALARM, %eax
    movl $ALARM_SIZE, %edx
    call blockcall
    cmpl $0xD0, %eax
    jne ac_fail

    /* Q$Crc over "sysg" (the start message) from 0xFFFFFF. */
    leal (msg_start - base)(%esi), %edx
    movl %edx, Q9X_CRC_START(%ebx)
    movl $4, Q9X_CRC_COUNT(%ebx)
    movl $0xFFFFFF, Q9X_CRC_ACCUM(%ebx)
    movl $Q9_SVC_CRC, %eax
    movl $24, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail
    cmpl $0x26CB5F, Q9X_CRC_ACCUM(%ebx)
    jne ac_fail

    /* Q$Strap: one routine for vector 2, then the end mark; a vector
     * beyond 15 is refused with 0x85. */
    leal IC_STRAP(%ebx), %edx
    movl $2, (%edx)
    leal (strap_routine - base)(%esi), %ecx
    movl %ecx, 4(%edx)
    movl $-1, 8(%edx)
    movl %esp, Q9X_STRAP_STACK(%ebx)
    movl %edx, Q9X_STRAP_TABLE(%ebx)
    movl $Q9_SVC_STRAP, %eax
    movl $20, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail
    leal IC_STRAP(%ebx), %edx
    movl $16, (%edx)
    movl $Q9_SVC_STRAP, %eax
    movl $20, %edx
    call blockcall
    cmpl $0x85, %eax
    jne ac_fail

    /* An exception routine for vector 6 takes the ud2 below: it gets
     * EAX = 6 and the old EIP/ESP on its stack and continues behind the
     * instruction; then the routine is removed again. */
    leal IC_STRAP(%ebx), %edx
    movl $6, (%edx)
    leal (ud2_routine - base)(%esi), %ecx
    movl %ecx, 4(%edx)
    movl $-1, 8(%edx)
    movl $0, Q9X_STRAP_STACK(%ebx)      /* use the current stack */
    movl %edx, Q9X_STRAP_TABLE(%ebx)
    movl $Q9_SVC_STRAP, %eax
    movl $20, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail
    pushl %ebp
    xorl %ebp, %ebp
    ud2
    movl %ebp, %ecx                     /* 0x5A when the routine ran */
    popl %ebp
    cmpl $0x5A, %ecx
    jne ac_fail
    leal IC_STRAP(%ebx), %edx
    movl $0, 4(%edx)                    /* routine 0: remove */
    movl $Q9_SVC_STRAP, %eax
    movl $20, %edx
    call blockcall
    testl %eax, %eax
    jnz ac_fail

    /* Q$Sigmask: raise, lower; any other mode is refused. */
    Q9X_SVC Q9_SVC_SIGMASK, $1, $0, $0, $0
    testl %eax, %eax
    jnz ac_fail
    Q9X_SVC Q9_SVC_SIGMASK, $0xFFFFFFFF, $0, $0, $0
    testl %eax, %eax
    jnz ac_fail
    Q9X_SVC Q9_SVC_SIGMASK, $5, $0, $0, $0
    cmpl $0xE1, %eax
    jne ac_fail

    xorl %eax, %eax
    jmp ac_done
ac_fail:
    movl $1, %eax
ac_done:
    addl $NC_AREA, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     strap_routine
// Description:  Exception routine handed to Q$Strap by the test (never entered).
// Parameter:    void                             no parameter
// Return:       never entered
//-------------------------------------------------------------------------------------------------
strap_routine:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     ud2_routine
// Description:  Exception routine of the vector 6 test: marks EBP when it got the right exception
//               number, then resumes behind the faulting ud2 with the stack of that moment.
// Parameter:    EAX                              exception number, 4(%esp) - old EIP, 12(%esp) -
//                                                old ESP
// Return:       Never; jumps back into alarm_checks.
//-------------------------------------------------------------------------------------------------
ud2_routine:
    cmpl $6, %eax
    jne ud2_resume
    movl $0x5A, %ebp
ud2_resume:
    movl 4(%esp), %edx                  /* old EIP: the ud2 */
    movl 12(%esp), %esp                 /* old ESP */
    addl $2, %edx                       /* behind the instruction */
    jmp *%edx

//-------------------------------------------------------------------------------------------------
// Function:     tlink_q9trap
// Description:  Q$Tlink: link the test trap handler "q9trap" to trap 5.
// Parameter:    EBX                              room for the parameter block
//               ESI                              run address of "base"
// Return:       EAX - error code; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
tlink_q9trap:
    movw $5, Q9X_TLINK_TRAP(%ebx)
    leal (name_trap - base)(%esi), %edx
    movl %edx, Q9X_TLINK_NAME(%ebx)
    movl $0, Q9X_TLINK_PARAMS(%ebx)
    movl $0, Q9X_TLINK_MEMSIZE(%ebx)
    movl $Q9_SVC_TLINK, %eax
    movl $34, %edx
    jmp blockcall

//-------------------------------------------------------------------------------------------------
// Function:     trap_uninit
// Description:  "Uninitialised trap" entry of this module (header +0x28): the kernel enters it for
//               a trap call without a linked handler. A real program links the handler here and
//               repeats the call; this test just continues behind the call with a mark in EAX.
// Parameter:    void                             no parameter
// Return:       Behind the trap call (INT + two words) with EAX = 0x55AA.
//-------------------------------------------------------------------------------------------------
trap_uninit:
    popl %edx
    popl %ecx
    addl $6, %ecx
    movl $0x55AA, %eax
    jmp *%ecx

//-------------------------------------------------------------------------------------------------
// Function:     semacall
// Description:  Q$Sema with the 20-byte block at EBX (record and operation set).
// Parameter:    EBX                              parameter block
// Return:       EAX - error code; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
semacall:
    movl $Q9_SVC_SEMA, %eax
    movl $20, %edx
    jmp blockcall

//-------------------------------------------------------------------------------------------------
// Function:     blockcall
// Description:  Issue a system call with a hand-made block at EBX.
// Parameter:    EAX                              function code
//               EDX                              block size
//               EBX                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
blockcall:
    movw %ax, Q9X_PB_CODE(%ebx)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%ebx)
    movl $0, Q9X_PB_ERROR(%ebx)
    movl %edx, Q9X_PB_PARAMSIZE(%ebx)
    movl %ebx, %eax
    movl %ebx, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%ebx), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     evcall
// Description:  Issue Q$Event with the block at EBX (fields filled by the caller).
// Parameter:    EAX                              operation
//               EBX                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
evcall:
    movw $Q9_SVC_EVENT, Q9X_PB_CODE(%ebx)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%ebx)
    movl $0, Q9X_PB_ERROR(%ebx)
    movl $Q9X_EV_BLOCK, Q9X_PB_PARAMSIZE(%ebx)
    movw %ax, Q9X_EV_OP(%ebx)
    movl %ebx, %eax
    movl %ebx, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%ebx), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     usema_checks
// Description:  Usemaphores (Q$Usema) and EV_TRYWAIT: - "q9usem" created with value 0 belongs to
//               us: try P is EAGAIN; an ordinary wait on it and a usemaphore operation on an
//               ordinary event fail with QErr$EvntID; - q9event (usemaphore mode) waits in P; our
//               V hands it over; it ends as the owner, so the usemaphore needs a reset: try P
//               gives QErr$USRst (0xB5), RESET succeeds once (then 0xB6); V, try P, V; - its link
//               ended with it: after our unlink the usemaphore can be deleted; - EV_TRYWAIT on an
//               ordinary event: EAGAIN out of range, else taken.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBX, EBP destroyed
//-------------------------------------------------------------------------------------------------
usema_checks:
    pushl %edi
    subl $USEMA_AREA, %esp
    movl %esp, %ebx                     /* event block at 0, fork block above */

    leal (name_usem - base)(%esi), %edx /* create, owned by us */
    movw $-1, Q9X_EV_CR_WINC(%ebx)
    movw $1, Q9X_EV_CR_SINC(%ebx)
    movw $3, Q9X_EV_CR_PERM(%ebx)
    movw $0, Q9X_EV_CR_COLOR(%ebx)
    movl %edx, Q9X_EV_CR_NAME(%ebx)
    movl $0, Q9X_EV_CR_VALUE(%ebx)
    movl $(Q9X_EVOP_CREAT | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    jnz us_fail
    movl Q9X_EV_CR_ID(%ebx), %ebp       /* usemaphore ID */
    call us_try
    cmpl $0x70001, %eax                 /* owned by us: EAGAIN */
    jne us_fail
    movl %ebp, Q9X_EV_ID(%ebx)          /* ordinary operation: QErr$EvntID */
    movl $Q9X_EVOP_READ, %eax
    call evcall
    cmpl $0xA7, %eax
    jne us_fail

    leal (name_event - base)(%esi), %edx  /* q9event in usemaphore mode */
    leal USEMA_FORK(%ebx), %ecx
    movl $0, Q9X_FORK_PRIORITY(%ecx)    /* priority and paths */
    movl %edx, Q9X_FORK_NAME(%ecx)
    leal (name_usem - base)(%esi), %edx
    movl %edx, Q9X_FORK_PARAMS(%ecx)
    movl $0, Q9X_FORK_MEMSIZE(%ecx)
    movl $1, Q9X_FORK_PARSIZE(%ecx)
    movl $0, Q9X_FORK_TYLAN(%ecx)       /* type and orphan flag */
    pushl %ebx
    movl %ecx, %ebx
    movl $Q9_SVC_FORK, %eax
    movl $40, %edx
    call blockcall
    movl Q9X_FORK_PROCID(%ebx), %edi    /* child ID */
    popl %ebx
    testl %eax, %eax
    jnz us_fail
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0 /* the child waits in P */
    movl %ebp, Q9X_EV_ID(%ebx)          /* V: hand over to the child */
    movl $(Q9X_EVOP_SIGNL | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    jnz us_fail
    Q9X_SVC Q9_SVC_WAITPID, %edi, $0, $0, $0
    testl %eax, %eax
    jnz us_fail
    cmpl $0x60, %ecx                    /* P succeeded, ended as owner */
    jne us_fail

    call us_try                         /* owner ended: needs a reset */
    cmpl $0xB5, %eax
    jne us_fail
    movl $(Q9X_EVOP_RESET | Q9X_EVOP_SEMA), %eax
    call us_bounds
    testl %eax, %eax
    jnz us_fail
    movl $(Q9X_EVOP_RESET | Q9X_EVOP_SEMA), %eax
    call us_bounds
    cmpl $0xB6, %eax
    jne us_fail
    call us_signal                      /* V, try P, V */
    jnz us_fail
    call us_try
    testl %eax, %eax
    jnz us_fail
    call us_signal
    jnz us_fail

    movl %ebp, Q9X_EV_ID(%ebx)          /* our link; the child's is gone */
    movl $(Q9X_EVOP_UNLNK | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    jnz us_fail
    leal (name_usem - base)(%esi), %edx
    movl %edx, Q9X_EV_DEL_NAME(%ebx)
    movl $(Q9X_EVOP_DELET | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    jnz us_fail

    /* EV_TRYWAIT on an ordinary event "q9evt" (value 0, range 1..1). */
    leal (name_evt - base)(%esi), %edx
    movw $-1, Q9X_EV_CR_WINC(%ebx)
    movw $1, Q9X_EV_CR_SINC(%ebx)
    movw $3, Q9X_EV_CR_PERM(%ebx)
    movw $0, Q9X_EV_CR_COLOR(%ebx)
    movl %edx, Q9X_EV_CR_NAME(%ebx)
    movl $0, Q9X_EV_CR_VALUE(%ebx)
    movl $Q9X_EVOP_CREAT, %eax
    call evcall
    testl %eax, %eax
    jnz us_fail
    movl Q9X_EV_CR_ID(%ebx), %ebp
    movl $Q9X_EVOP_TRYWAIT, %eax
    call us_bounds
    cmpl $0x70001, %eax
    jne us_fail
    movl %ebp, Q9X_EV_ID(%ebx)          /* usemaphore op on it: QErr$EvntID */
    movl $(Q9X_EVOP_SIGNL | Q9X_EVOP_SEMA), %eax
    call evcall
    cmpl $0xA7, %eax
    jne us_fail
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $0, Q9X_EV_ACTV(%ebx)
    movl $Q9X_EVOP_SIGNL, %eax          /* value 1 */
    call evcall
    testl %eax, %eax
    jnz us_fail
    movl $Q9X_EVOP_TRYWAIT, %eax        /* in range: taken, back to 0 */
    call us_bounds
    testl %eax, %eax
    jnz us_fail
    cmpl $1, Q9X_EV_VALUE(%ebx)
    jne us_fail
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $Q9X_EVOP_UNLNK, %eax
    call evcall
    leal (name_evt - base)(%esi), %edx
    movl %edx, Q9X_EV_DEL_NAME(%ebx)
    movl $Q9X_EVOP_DELET, %eax
    call evcall
    testl %eax, %eax
    jnz us_fail

    xorl %eax, %eax
    jmp us_done
us_fail:
    movl $1, %eax
us_done:
    addl $USEMA_AREA, %esp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mdir_checks
// Description:  Module directories (Q$Mkmdir, Q$Chmdir, Q$Altmdir, Q$Delmdir,
//               Q$Cmdperm, Q$Getmdp, Q$Gmoddr, Q$Link with directory paths):
//                 - "q9md" is created once (again: QErr$KwnMod), "nope/x" has no parent;
//                 - in the root, Q$Gmoddr gives the directory node first;
//                 - current "q9md": Q$Getmdp "/q9md" and "/", Q$Gmoddr copies nothing,
//                   a plain name is still found through the alternate directory (root);
//                 - alternate "/q9md" too: the plain name is not found, "/q9event" is;
//                 - "q9md/sub": QErr$DNE for q9md, path "/q9md/sub", QErr$ModBsy while used;
//                 - the root cannot be deleted; at the end both are gone again.
// Parameter:    ESI                              run address of "base"
// Return:       EAX                              0 when every check passed, 1 otherwise;
//                                                EBX, EBP destroyed
//-------------------------------------------------------------------------------------------------
    .equ MD_AREA, 128                   /* two 64-byte path buffers */
mdir_checks:
    pushl %edi
    subl $MD_AREA, %esp
    movl %esp, %edi                     /* buffer 1 */
    leal 64(%esp), %ebp                 /* buffer 2 */

    leal (md_dir - base)(%esi), %ebx
    Q9X_SVC Q9_SVC_MKMDIR, %ebx, $0x0777, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_MKMDIR, %ebx, $0x0777, $0, $0
    cmpl $0xE7, %eax                    /* exists */
    jne md_fail
    leal (md_bad - base)(%esi), %edx
    Q9X_SVC Q9_SVC_MKMDIR, %edx, $0x0777, $0, $0
    cmpl $0xDD, %eax                    /* no directory "nope" */
    jne md_fail
    Q9X_SVC Q9_SVC_CMDPERM, %ebx, $0x0755, $0, $0
    testl %eax, %eax
    jnz md_fail

    Q9X_SVC Q9_SVC_GMODDR, %edi, $0x60, $0, $0   /* root: directory first */
    testl %eax, %eax
    jnz md_fail
    cmpl $0x60, %ecx
    jne md_fail
    testl $1, 0x24(%edi)                /* node status: directory */
    jz md_fail
    cmpw $0x0755, 0x08(%edi)            /* node access */
    jne md_fail
    movl (%edi), %edx
    cmpl $0x646D3971, (%edx)            /* "q9md" */
    jne md_fail

    Q9X_SVC Q9_SVC_CHMDIR, %ebx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_GETMDP, %edi, %ebp, $0, $0
    testl %eax, %eax
    jnz md_fail
    cmpl $0x6D39712F, (%edi)            /* "/q9m" */
    jne md_fail
    cmpw $0x0064, 4(%edi)               /* "d" */
    jne md_fail
    cmpw $0x002F, (%ebp)                /* "/" */
    jne md_fail
    Q9X_SVC Q9_SVC_GMODDR, %edi, $0x60, $0, $0   /* empty directory */
    testl %eax, %eax
    jnz md_fail
    testl %ecx, %ecx
    jnz md_fail
    leal (name_event - base)(%esi), %edx  /* through the alternate (root) */
    call md_link_unlink
    jnz md_fail

    leal (md_abs - base)(%esi), %edx
    Q9X_SVC Q9_SVC_ALTMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    leal (name_event - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    cmpl $0xDD, %eax                    /* neither directory has it */
    jne md_fail
    leal (md_absmod - base)(%esi), %edx /* "/q9event": from the root */
    call md_link_unlink
    jnz md_fail
    leal (md_relmod - base)(%esi), %edx /* "q9md/q9event": no such path */
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    cmpl $0xDD, %eax
    jne md_fail

    leal (md_root - base)(%esi), %edx   /* back to the root */
    Q9X_SVC Q9_SVC_CHMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    leal (md_root - base)(%esi), %edx
    Q9X_SVC Q9_SVC_ALTMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail

    leal (md_sub - base)(%esi), %edx    /* q9md/sub */
    Q9X_SVC Q9_SVC_MKMDIR, %edx, $0x0777, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_DELMDIR, %ebx, $0, $0, $0
    cmpl $0xEE, %eax                    /* not empty */
    jne md_fail
    leal (md_sub - base)(%esi), %edx
    Q9X_SVC Q9_SVC_CHMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_GETMDP, %edi, %ebp, $0, $0
    testl %eax, %eax
    jnz md_fail
    cmpl $0x6D39712F, (%edi)            /* "/q9m" */
    jne md_fail
    cmpl $0x75732F64, 4(%edi)           /* "d/su" */
    jne md_fail
    cmpw $0x0062, 8(%edi)               /* "b" */
    jne md_fail
    leal (md_abs - base)(%esi), %edx    /* "/q9md" itself is not in use */
    Q9X_SVC Q9_SVC_CHMDIR, %edx, $0, $0, $0  /* now it is: sub is free */
    testl %eax, %eax
    jnz md_fail
    leal (md_sub - base)(%esi), %edx    /* relative to q9md: "q9md/sub"
                                           does not exist there */
    Q9X_SVC Q9_SVC_DELMDIR, %edx, $0, $0, $0
    cmpl $0xDD, %eax
    jne md_fail
    leal (md_root - base)(%esi), %edx
    Q9X_SVC Q9_SVC_CHMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    leal (md_abs - base)(%esi), %edx
    Q9X_SVC Q9_SVC_DELMDIR, %edx, $0, $0, $0
    cmpl $0xEE, %eax                    /* still has "sub" */
    jne md_fail
    leal (md_sub - base)(%esi), %edx
    Q9X_SVC Q9_SVC_DELMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail

    leal (md_abs - base)(%esi), %edx    /* busy while it is current */
    Q9X_SVC Q9_SVC_CHMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_DELMDIR, %edx, $0, $0, $0
    cmpl $0xD1, %eax
    jne md_fail
    leal (md_root - base)(%esi), %edx
    Q9X_SVC Q9_SVC_CHMDIR, %edx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_DELMDIR, %edx, $0, $0, $0  /* the root: QErr$Param */
    cmpl $0xE1, %eax
    jne md_fail
    Q9X_SVC Q9_SVC_DELMDIR, %ebx, $0, $0, $0
    testl %eax, %eax
    jnz md_fail
    Q9X_SVC Q9_SVC_CHMDIR, %ebx, $0, $0, $0
    cmpl $0xDD, %eax                    /* gone */
    jne md_fail

    xorl %eax, %eax
    jmp md_done
md_fail:
    movl $1, %eax
md_done:
    addl $MD_AREA, %esp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     md_link_unlink
// Description:  Q$Link the module named at EDX, then Q$Unlink it; flags from TEST of the error
//               code.
// Parameter:    void                             no parameter
// Return:       EAX = error code, flags from TEST
//-------------------------------------------------------------------------------------------------
md_link_unlink:
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz 1f
    movl %ecx, %edx                     /* module header */
    Q9X_SVC Q9_SVC_UNLINK, %edx, $0, $0, $0
    testl %eax, %eax
1:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     us_bounds
// Description:  Operation in EAX on event EBP with the bounds 1..1.
// Parameter:    void                             no parameter
// Return:       EAX = error code
//-------------------------------------------------------------------------------------------------
us_bounds:
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $1, Q9X_EV_MIN(%ebx)
    movl $1, Q9X_EV_MAX(%ebx)
    jmp evcall

//-------------------------------------------------------------------------------------------------
// Function:     us_try
// Description:  Try P on usemaphore EBP.
// Parameter:    void                             no parameter
// Return:       EAX = error code
//-------------------------------------------------------------------------------------------------
us_try:
    movl $(Q9X_EVOP_TRYWAIT | Q9X_EVOP_SEMA), %eax
    jmp us_bounds

//-------------------------------------------------------------------------------------------------
// Function:     us_signal
// Description:  V on usemaphore EBP; flags set by TEST of the result.
// Parameter:    void                             no parameter
// Return:       EAX = error code, flags from TEST
//-------------------------------------------------------------------------------------------------
us_signal:
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $0, Q9X_EV_ACTV(%ebx)
    movl $(Q9X_EVOP_SIGNL | Q9X_EVOP_SEMA), %eax
    call evcall
    testl %eax, %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     event_child
// Description:  Fork q9event and give it time to wait for the event.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - error code of the fork; EDX - child process ID
//-------------------------------------------------------------------------------------------------
event_child:
    pushl %edi
    leal (name_event - base)(%esi), %edi
    call fork
    movl %ecx, %edx
    popl %edi
    testl %eax, %eax
    jnz event_child_done
    pushl %edx
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0
    popl %edx
    xorl %eax, %eax
event_child_done:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     event_checks
// Description:  Events, time and service 24: - create "q9evt" (wait increment -1, signal increment
//               1, value 0); a second create fails with QErr$EvBusy; - q9event waits for value 1;
//               EV_SIGNL wakes it (it sees 1, the wait increment brings the value back to 0); a
//               second waiter is ended by signal 3 (0xE9, signal reported, intercept ran); -
//               EV_SETOR/EV_ALLSET/EV_SETAND, EV_READ, EV_INFO; - EV_UNLNK, EV_DELET, then the
//               name and the ID are unknown; - Q$Time reports the tick rate, Q$Stime sets the
//               seconds; - service 24 (yield) succeeds.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBX, EBP destroyed
//-------------------------------------------------------------------------------------------------
event_checks:
    pushl %edi
    subl $EV_AREA, %esp
    movl %esp, %ebx                     /* block; info buffer above it */

    leal (name_evt - base)(%esi), %edx
    movw $-1, Q9X_EV_CR_WINC(%ebx)
    movw $1, Q9X_EV_CR_SINC(%ebx)
    movw $3, Q9X_EV_CR_PERM(%ebx)
    movw $0, Q9X_EV_CR_COLOR(%ebx)
    movl %edx, Q9X_EV_CR_NAME(%ebx)
    movl $0, Q9X_EV_CR_VALUE(%ebx)
    movl $Q9X_EVOP_CREAT, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    movl Q9X_EV_CR_ID(%ebx), %ebp       /* event ID */
    movl $Q9X_EVOP_CREAT, %eax
    call evcall
    cmpl $0xA9, %eax                    /* QErr$EvBusy: name in use */
    jne ec_fail

    /* Waiter woken by EV_SIGNL (value 0 -> 1, old value reported). */
    call event_child
    testl %eax, %eax
    jnz ec_fail
    movl %edx, %edi                     /* child ID */
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $0, Q9X_EV_ACTV(%ebx)
    movl $Q9X_EVOP_SIGNL, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    cmpl $0, Q9X_EV_VALUE(%ebx)
    jne ec_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    cmpl %edi, %edx
    jne ec_fail
    cmpl $0x41, %ecx                    /* satisfied, value 1 seen */
    jne ec_fail

    /* Waiter ended by a signal. */
    call event_child
    testl %eax, %eax
    jnz ec_fail
    movl %edx, %edi
    Q9X_SVC Q9_SVC_SEND, %edi, $3, $0, $0
    testl %eax, %eax
    jnz ec_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    cmpl %edi, %edx
    jne ec_fail
    cmpl $0x53, %ecx                    /* signal 3, intercept ran */
    jne ec_fail

    /* The wait increment brought the value back to 0. */
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $Q9X_EVOP_READ, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    cmpl $0, Q9X_EV_VALUE(%ebx)
    jne ec_fail

    /* Bit operations: set bit 4, wait for it (satisfied at once),
     * clear everything again. */
    movl $0x10, Q9X_EV_SMASK(%ebx)
    movl $0, Q9X_EV_SACTV(%ebx)
    movl $Q9X_EVOP_SETOR, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    movl $0x10, Q9X_EV_MASK(%ebx)
    movl $Q9X_EVOP_ALLSET, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    cmpl $0x10, Q9X_EV_VALUE(%ebx)
    jne ec_fail
    movl $0, Q9X_EV_SMASK(%ebx)
    movl $0, Q9X_EV_SACTV(%ebx)
    movl $Q9X_EVOP_SETAND, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail

    /* EV_INFO from slot 1: ID and name of our event. */
    movl $1, Q9X_EV_ID(%ebx)
    movl $EV_INFO_SIZE, Q9X_EV_INFO_SIZE(%ebx)
    leal EV_BLOCK_AREA(%ebx), %edx
    movl %edx, Q9X_EV_INFO_BUF(%ebx)
    movl $Q9X_EVOP_INFO, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    cmpl %ebp, EV_BLOCK_AREA(%ebx)
    jne ec_fail
    cmpl $0x76653971, EV_BLOCK_AREA + 0x14(%ebx)    /* "q9ev" */
    jne ec_fail

    /* Unlink and delete; afterwards name and ID are unknown. */
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $Q9X_EVOP_UNLNK, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    leal (name_evt - base)(%esi), %edx
    movl %edx, Q9X_EV_DEL_NAME(%ebx)
    movl $Q9X_EVOP_DELET, %eax
    call evcall
    testl %eax, %eax
    jnz ec_fail
    movl $Q9X_EVOP_DELET, %eax
    call evcall
    cmpl $0xA8, %eax                    /* QErr$EvNF */
    jne ec_fail
    movl %ebp, Q9X_EV_ID(%ebx)
    movl $Q9X_EVOP_READ, %eax
    call evcall
    cmpl $0xA7, %eax                    /* QErr$EvntID */
    jne ec_fail

    /* Time: rate 100 in the high word of the ticks; Q$Stime sets the
     * seconds (and restarts the second). */
    Q9X_SVC Q9_SVC_TIME, $0, $0, $0, $0
    testl %eax, %eax
    jnz ec_fail
    shrl $16, %ecx
    cmpl $100, %ecx
    jne ec_fail
    Q9X_SVC Q9_SVC_STIME, $1000, $0, $0, $0
    testl %eax, %eax
    jnz ec_fail
    Q9X_SVC Q9_SVC_TIME, $0, $0, $0, $0
    cmpl $1000, %edx
    jne ec_fail

    Q9X_SVC Q9_SVC_YIELD, $0, $0, $0, $0
    testl %eax, %eax
    jnz ec_fail

    xorl %eax, %eax
    jmp ec_done
ec_fail:
    movl $1, %eax
ec_done:
    addl $EV_AREA, %esp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     pc_intercept
// Description:  Intercept routine of proc_checks: counts the signals it receives in the word its
//               data pointer (EBX) points to.
// Parameter:    EAX                              signal code
//               EBX                              counter address
// Return:       Never (Q$Rte resumes the interrupted code).
//-------------------------------------------------------------------------------------------------
pc_intercept:
    incl (%ebx)
    Q9X_SVC Q9_SVC_RTE, $0, $0, $0, $0

//-------------------------------------------------------------------------------------------------
// Function:     proc_checks
// Description:  Signal queue and process control: Q$Sigrs refuses 0 and more than the kernel can
//               hold (QErr$NoRAM), and a smaller queue while signals are pending; with a queue of
//               2 a third masked signal is refused (QErr$USigP); Q$Clrsigs drops the pending ones
//               (nothing reaches the intercept routine afterwards) and refuses an unknown process;
//               a masked signal is delivered once when unmasked. Q$Sspd suspends the sleeping
//               q9sig (its sleep ends, but it does not run) until Q$Aproc activates it; it then
//               exits with 7. Q$Aproc also ends the sleep of a second q9sig. Q$Sspd refuses an
//               unknown process. Q$Linkm links q9sub by address (entry as in the header; a wrong
//               type or an address inside the module: QErr$MNF); Q$Slinkm installs it in library
//               slot 4 (its entry works, the slot is then busy, module 0 frees it) and refuses a
//               program module. Q$Sleep reports the time left and the signal; one tick gives up
//               the slice only. Q$Fmod and Q$Nproc are for system state only; Q$Sysdbg works for
//               the superuser.
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBX, EBP destroyed
//-------------------------------------------------------------------------------------------------
proc_checks:
    pushl %edi
    subl $PC_AREA, %esp
    movl %esp, %ebx
    movl $0, PC_COUNT(%ebx)

    /* Signal queue size, clearing, delivery after unmasking. */
    Q9X_SVC Q9_SVC_SIGRS, $0, $0, $0, $0
    cmpl $0xE1, %eax
    jne pc_fail
    Q9X_SVC Q9_SVC_SIGRS, $100000, $0, $0, $0
    cmpl $0xED, %eax
    jne pc_fail
    Q9X_SVC Q9_SVC_SIGRS, $2, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    leal (pc_intercept - base)(%esi), %edx
    leal PC_COUNT(%ebx), %ecx
    Q9X_SVC Q9_SVC_ICPT, %edx, %ecx, $0, $0
    Q9X_SVC Q9_SVC_ID, $0, $0, $0, $0
    movl %edx, %edi                     /* our process ID */
    Q9X_SVC Q9_SVC_SIGMASK, $1, $0, $0, $0
    Q9X_SVC Q9_SVC_SEND, %edi, $5, $0, $0
    testl %eax, %eax
    jnz pc_fail_unmask
    Q9X_SVC Q9_SVC_SEND, %edi, $6, $0, $0
    testl %eax, %eax
    jnz pc_fail_unmask
    Q9X_SVC Q9_SVC_SEND, %edi, $7, $0, $0
    cmpl $0xE9, %eax                    /* queue of 2 is full */
    jne pc_fail_unmask
    Q9X_SVC Q9_SVC_SIGRS, $1, $0, $0, $0
    cmpl $0xE1, %eax                    /* smaller while signals wait */
    jne pc_fail_unmask
    Q9X_SVC Q9_SVC_CLRSIGS, $999, $0, $0, $0
    cmpl $0xE0, %eax
    jne pc_fail_unmask
    Q9X_SVC Q9_SVC_CLRSIGS, %edi, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail_unmask
    Q9X_SVC Q9_SVC_SIGMASK, $0, $0, $0, $0
    cmpl $0, PC_COUNT(%ebx)             /* nothing was left to deliver */
    jne pc_fail
    Q9X_SVC Q9_SVC_SIGMASK, $1, $0, $0, $0
    Q9X_SVC Q9_SVC_SEND, %edi, $5, $0, $0
    Q9X_SVC Q9_SVC_SIGMASK, $0, $0, $0, $0
    cmpl $1, PC_COUNT(%ebx)             /* delivered once */
    jne pc_fail
    Q9X_SVC Q9_SVC_SIGRS, $32, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    Q9X_SVC Q9_SVC_ICPT, $0, $0, $0, $0

    /* Q$Sspd and Q$Aproc with q9sig. */
    leal (name_sig - base)(%esi), %edi
    call fork
    jnz pc_fail
    movl %ecx, %ebp                     /* child ID */
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0 /* it installs the intercept, sleeps */
    Q9X_SVC Q9_SVC_SSPD, %ebp, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    Q9X_SVC Q9_SVC_SSPD, $999, $0, $0, $0
    cmpl $0xE0, %eax
    jne pc_fail
    Q9X_SVC Q9_SVC_SLEEP, $3, $0, $0, $0 /* suspended: it must not run */
    Q9X_SVC Q9_SVC_APROC, %ebp, $0, $0, $0
    testl %eax, %eax                    /* QErr$IPrcID if it had run and ended */
    jnz pc_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    cmpl %ebp, %edx
    jne pc_fail
    cmpl $7, %ecx
    jne pc_fail
    call fork                           /* q9sig again */
    jnz pc_fail
    movl %ecx, %ebp
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0
    Q9X_SVC Q9_SVC_APROC, %ebp, $0, $0, $0   /* ends its sleep */
    testl %eax, %eax
    jnz pc_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    cmpl %ebp, %edx
    jne pc_fail
    cmpl $7, %ecx
    jne pc_fail

    /* Q$Linkm with q9sub (first linked by name for its address). */
    leal (name_sub - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    movl %ecx, %edi                     /* module header */
    Q9X_SVC Q9_SVC_LINKM, %edi, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    movl %edi, %edx
    addl 0x24(%edi), %edx               /* module + exec offset */
    cmpl %edx, %ecx
    jne pc_fail
    Q9X_SVC Q9_SVC_UNLINK, %edi, $0, $0, $0
    Q9X_SVC Q9_SVC_UNLINK, %edi, $0, $0, $0
    testl %eax, %eax
    jnz pc_fail
    Q9X_SVC Q9_SVC_LINKM, %edi, $0, $0x0100, $0  /* asks for a program */
    cmpl $0xDD, %eax
    jne pc_fail
    leal 2(%edi), %edx
    Q9X_SVC Q9_SVC_LINKM, %edx, $0, $0, $0
    cmpl $0xDD, %eax
    jne pc_fail

    /* Q$Slinkm: slot 4. */
    movw $4, Q9X_SLINKM_NUMBER(%ebx)
    movl %edi, Q9X_SLINKM_HEAD(%ebx)
    movl $Q9_SVC_SLINKM, %eax
    movl $PC_SLINKM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz pc_fail
    pushl %ebx
    movl Q9X_SLINKM_EXEC(%ebx), %eax
    movl Q9X_SLINKM_DATA(%ebx), %ebx
    call *%eax                          /* library entry */
    movl (%ebx), %edx
    popl %ebx
    cmpl $0x5A, %eax
    jne pc_fail
    cmpl $0x5A, %edx
    jne pc_fail
    movl $Q9_SVC_SLINKM, %eax            /* slot 4 is in use now */
    movl $PC_SLINKM_SIZE, %edx
    call blockcall
    cmpl $0xB3, %eax
    jne pc_fail
    movl $0, Q9X_SLINKM_HEAD(%ebx)      /* free it */
    movl $Q9_SVC_SLINKM, %eax
    movl $PC_SLINKM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz pc_fail
    leal (mod_start - base)(%esi), %edx /* sysgo: a program, no library */
    movl %edx, Q9X_SLINKM_HEAD(%ebx)
    movl $Q9_SVC_SLINKM, %eax
    movl $PC_SLINKM_SIZE, %edx
    call blockcall
    cmpl $0xDD, %eax
    jne pc_fail

    /* Q$Sleep reports the time left: a one-shot wake-up alarm after 5
     * ticks ends a sleep of 100 ticks with about 95 left and signal 0;
     * a sleep of one tick only gives up the slice (0 left). */
    movl $0, Q9X_ALARM_ID(%ebx)
    movw $1, Q9X_ALARM_CODE(%ebx)
    movl $5, Q9X_ALARM_TIME(%ebx)
    movl $1, Q9X_ALARM_SIGNAL(%ebx)
    movl $Q9_SVC_ALARM, %eax
    movl $ALARM_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz pc_fail
    Q9X_SVC Q9_SVC_SLEEP, $100, $0x55, $0, $0
    testl %eax, %eax
    jnz pc_fail
    cmpl $94, %edx                      /* ticks left */
    jb pc_fail
    cmpl $96, %edx
    ja pc_fail
    testl %ecx, %ecx                    /* signal: wake-up = 0 */
    jnz pc_fail
    Q9X_SVC Q9_SVC_SLEEP, $1, $0x55, $0, $0
    testl %eax, %eax
    jnz pc_fail
    testl %edx, %edx
    jnz pc_fail
    testl %ecx, %ecx
    jnz pc_fail

    /* System-state services; the system debugger call. */
    Q9X_SVC Q9_SVC_FMOD, $0, $0, $0, $0
    cmpl $0xD0, %eax
    jne pc_fail
    Q9X_SVC Q9_SVC_NPROC, $0, $0, $0, $0
    cmpl $0xD0, %eax
    jne pc_fail
    Q9X_SVC Q9_SVC_SYSDBG, $0x11, $0x22, $0, $0
    testl %eax, %eax
    jnz pc_fail

    xorl %eax, %eax
    jmp pc_done
pc_fail_unmask:
    Q9X_SVC Q9_SVC_CLRSIGS, %edi, $0, $0, $0
    Q9X_SVC Q9_SVC_SIGMASK, $0, $0, $0, $0
pc_fail:
    movl $1, %eax
pc_done:
    addl $PC_AREA, %esp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     dexec
// Description:  Q$Dexec for the child in EBP with the block at EBX; the breakpoint list lies at
//               DC_BPL in the same area.
// Parameter:    EAX                              mode
//               ECX                              instruction count
//               EDX                              number of breakpoints,
//               EBX                              block area
//               EBP                              child ID
// Return:       EAX - error code; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
dexec:
    movl %ebp, Q9X_DEXEC_ID(%ebx)
    movl %eax, Q9X_DEXEC_MODE(%ebx)
    movl $0, Q9X_DEXEC_PARAMS(%ebx)
    movl %ecx, Q9X_DEXEC_NUM(%ebx)
    movl $0, Q9X_DEXEC_TOTAL(%ebx)
    movl $0, Q9X_DEXEC_EXCEPT(%ebx)
    movl $0, Q9X_DEXEC_ADDR(%ebx)
    movw %dx, Q9X_DEXEC_NBPTS(%ebx)
    leal DC_BPL(%ebx), %ecx
    movl %ecx, Q9X_DEXEC_BPTS(%ebx)
    movl $0xFF, Q9X_DEXEC_STATUS(%ebx)
    movl $0, Q9X_DEXEC_EXIT(%ebx)
    movl $Q9_SVC_DEXEC, %eax
    movl $Q9X_DEXEC_SIZE, %edx
    call blockcall
    ret

//-------------------------------------------------------------------------------------------------
// Function:     dfork_dbgt
// Description:  Q$Dfork of q9dbgt with the register buffer at DC_REGS.
// Parameter:    EBX                              block area
//               ESI                              run address of "base"
// Return:       EAX - error code; EBP - child ID; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
dfork_dbgt:
    movl $0, Q9X_DFORK_PRIORITY(%ebx)   /* priority and path count */
    leal DC_REGS(%ebx), %eax
    movl %eax, Q9X_DFORK_REGS(%ebx)
    movl $0, Q9X_DFORK_FREGS(%ebx)
    leal (name_dbgt - base)(%esi), %eax
    movl %eax, Q9X_DFORK_NAME(%ebx)
    movl $0, Q9X_DFORK_PARAMS(%ebx)
    movl $0, Q9X_DFORK_MEMSIZE(%ebx)
    movl $0, Q9X_DFORK_PARSIZE(%ebx)
    movw $0, Q9X_DFORK_TYLAN(%ebx)
    movl $Q9_SVC_DFORK, %eax
    movl $DC_DFORK_SIZE, %edx
    call blockcall
    movl Q9X_DFORK_PROCID(%ebx), %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     dbg_checks
// Description:  Debugger interface with q9dbgt (instruction offsets see q9dbgt.S): Q$Dfork puts
//               the entry into the register buffer; COUNT 3 stops at +12 with EAX 3 (count used
//               up, 3 traced); with EAX 10 and EIP +10 from the buffer, HARD with a breakpoint at
//               +12 stops there with EAX 12 and the code byte restored; SOFT with a breakpoint at
//               +13 stops after one instruction; INACTV from the ud2 at +16 stops with the
//               exception (0x106 at +16); SOFT from +18 runs to its Q$Exit (status EXIT, exit
//               status 12), after which Q$Dexec is refused (QErr$PrcAbt) and Q$Dexit ends and
//               collects it. A signal to a stopped child is dropped. Unknown children are refused.
//               Q$Dattach takes over a sleeping q9sig (Q$Aproc cannot wake it), Q$Dexit lets it
//               run on to its normal end (7).
// Parameter:    ESI                              run address of "base"
// Return:       EAX - 0 when every check passed, 1 otherwise; EBX destroyed
//-------------------------------------------------------------------------------------------------
dbg_checks:
    pushl %edi
    pushl %ebp
    subl $DC_AREA, %esp
    movl %esp, %ebx

    call dfork_dbgt
    testl %eax, %eax
    jnz dc_fail
    movl DC_REGS + R_EIP(%ebx), %edi    /* entry of q9dbgt */
    testl %edi, %edi
    jz dc_fail
    cmpb $0xB8, (%edi)
    jne dc_fail

    /* COUNT 3 */
    movl $Q9X_DBG_M_COUNT, %eax
    movl $3, %ecx
    xorl %edx, %edx
    call dexec
    testl %eax, %eax
    jnz dc_fail
    cmpl $Q9X_DBG_S_FINISH, Q9X_DEXEC_STATUS(%ebx)
    jne dc_fail
    cmpl $0, Q9X_DEXEC_NUM(%ebx)
    jne dc_fail
    cmpl $3, Q9X_DEXEC_TOTAL(%ebx)
    jne dc_fail
    cmpl $3, DC_REGS + R_EAX(%ebx)
    jne dc_fail
    leal 12(%edi), %eax
    cmpl %eax, DC_REGS + R_EIP(%ebx)
    jne dc_fail

    /* HARD, breakpoint at +12, from +10 with EAX 10 */
    movl $10, DC_REGS + R_EAX(%ebx)
    leal 10(%edi), %eax
    movl %eax, DC_REGS + R_EIP(%ebx)
    leal 12(%edi), %eax
    movl %eax, DC_BPL(%ebx)
    movl $Q9X_DBG_M_HARD, %eax
    xorl %ecx, %ecx
    movl $1, %edx
    call dexec
    testl %eax, %eax
    jnz dc_fail
    cmpl $Q9X_DBG_S_BRKPNT, Q9X_DEXEC_STATUS(%ebx)
    jne dc_fail
    leal 12(%edi), %eax
    cmpl %eax, DC_REGS + R_EIP(%ebx)
    jne dc_fail
    cmpl $12, DC_REGS + R_EAX(%ebx)
    jne dc_fail
    cmpb $0x90, 12(%edi)                /* breakpoint removed again */
    jne dc_fail

    /* SOFT, breakpoint at +13 */
    leal 13(%edi), %eax
    movl %eax, DC_BPL(%ebx)
    movl $Q9X_DBG_M_SOFT, %eax
    xorl %ecx, %ecx
    movl $1, %edx
    call dexec
    testl %eax, %eax
    jnz dc_fail
    cmpl $Q9X_DBG_S_BRKPNT, Q9X_DEXEC_STATUS(%ebx)
    jne dc_fail
    leal 13(%edi), %eax
    cmpl %eax, DC_REGS + R_EIP(%ebx)
    jne dc_fail
    cmpl $1, Q9X_DEXEC_TOTAL(%ebx)
    jne dc_fail

    /* INACTV from the ud2 */
    leal 16(%edi), %eax
    movl %eax, DC_REGS + R_EIP(%ebx)
    movl $Q9X_DBG_M_INACTV, %eax
    xorl %ecx, %ecx
    xorl %edx, %edx
    call dexec
    testl %eax, %eax
    jnz dc_fail
    cmpl $Q9X_DBG_S_EXCEPT, Q9X_DEXEC_STATUS(%ebx)
    jne dc_fail
    cmpl $0x106, Q9X_DEXEC_EXCEPT(%ebx)
    jne dc_fail
    leal 16(%edi), %eax
    cmpl %eax, Q9X_DEXEC_ADDR(%ebx)
    jne dc_fail

    /* SOFT from +18 to its Q$Exit */
    leal 18(%edi), %eax
    movl %eax, DC_REGS + R_EIP(%ebx)
    movl $Q9X_DBG_M_SOFT, %eax
    xorl %ecx, %ecx
    xorl %edx, %edx
    call dexec
    testl %eax, %eax
    jnz dc_fail
    cmpl $Q9X_DBG_S_EXIT, Q9X_DEXEC_STATUS(%ebx)
    jne dc_fail
    cmpl $12, Q9X_DEXEC_EXIT(%ebx)
    jne dc_fail
    movl $Q9X_DBG_M_COUNT, %eax
    movl $1, %ecx
    xorl %edx, %edx
    call dexec
    cmpl $0xE4, %eax                    /* ended: QErr$PrcAbt */
    jne dc_fail
    Q9X_SVC Q9_SVC_DEXIT, %ebp, $0, $0, $0
    testl %eax, %eax
    jnz dc_fail
    Q9X_SVC Q9_SVC_DEXIT, %ebp, $0, $0, $0
    cmpl $0xE0, %eax                    /* collected: gone */
    jne dc_fail

    /* A signal to a stopped child is dropped; unknown children. */
    call dfork_dbgt
    testl %eax, %eax
    jnz dc_fail
    Q9X_SVC Q9_SVC_SEND, %ebp, $3, $0, $0
    testl %eax, %eax
    jnz dc_fail
    movl $Q9X_DBG_M_COUNT, %eax
    movl $1, %ecx
    xorl %edx, %edx
    call dexec
    testl %eax, %eax
    jnz dc_fail
    cmpl $Q9X_DBG_S_FINISH, Q9X_DEXEC_STATUS(%ebx)
    jne dc_fail
    Q9X_SVC Q9_SVC_DEXIT, %ebp, $0, $0, $0
    testl %eax, %eax
    jnz dc_fail
    movl $999, %ebp
    movl $Q9X_DBG_M_COUNT, %eax
    movl $1, %ecx
    xorl %edx, %edx
    call dexec
    cmpl $0xE0, %eax
    jne dc_fail

    /* Q$Dattach to a sleeping q9sig, Q$Dexit lets it run on. */
    leal (name_sig - base)(%esi), %edi
    call fork
    jnz dc_fail
    movl %ecx, %ebp
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0
    movl %ebp, Q9X_DATTACH_ID(%ebx)
    leal DC_REGS(%ebx), %eax
    movl %eax, Q9X_DATTACH_REGS(%ebx)
    movl $0, Q9X_DATTACH_FREGS(%ebx)
    movl $0, DC_REGS + R_EIP(%ebx)
    movl $Q9_SVC_DATTACH, %eax
    movl $DC_DATTACH_SIZE, %edx
    call blockcall
    testl %eax, %eax
    jnz dc_fail
    cmpl $0, DC_REGS + R_EIP(%ebx)      /* its registers arrived */
    je dc_fail
    Q9X_SVC Q9_SVC_APROC, %ebp, $0, $0, $0
    cmpl $0xE0, %eax                    /* waits for its debugger */
    jne dc_fail
    Q9X_SVC Q9_SVC_DEXIT, %ebp, $0, $0, $0
    testl %eax, %eax
    jnz dc_fail
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz dc_fail
    cmpl %ebp, %edx
    jne dc_fail
    cmpl $7, %ecx
    jne dc_fail

    xorl %eax, %eax
    jmp dc_done
dc_fail:
    movl $1, %eax
dc_done:
    addl $DC_AREA, %esp
    popl %ebp
    popl %edi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry. The code is position independent: ESI holds the run address of
//               "base" and all data is addressed relative to it.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data base,
//               ESP                              copy of the parameter string
// Return:       Never; ends with Q$Exit, status 0 = all checks passed.
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl %eax, %ebp                     /* fork parameter record */
    movl %esp, %edi                     /* initial stack pointer */
    call base
base:
    popl %esi
    Q9X_PRINT msg_start, MSG_START_LEN

    /* Step 0: start state as on Q9: the record lies at the top of
     * the memory, ESP is the parameter copy, the parameter string comes
     * from the init module ("q9 test" + NUL = 8 bytes), priority 128. */
    cmpl %edi, Q9X_FP_PARAMS(%ebp)
    jne failed
    leal Q9X_FP_SIZE(%ebp), %edx
    cmpl %edx, Q9X_FP_MEMEND(%ebp)
    jne failed
    leal (mod_start - base)(%esi), %edx
    cmpl %edx, Q9X_FP_MODHEAD(%ebp)
    jne failed
    cmpl $8, Q9X_FP_PARSIZE(%ebp)
    jne failed
    cmpl $0x74203971, (%edi)            /* "q9 t" */
    jne failed
    cmpw $128, Q9X_FP_PRIORITY(%ebp)
    jne failed
    testl %ebx, %ebx                    /* static data pointer is set */
    jz failed

    /* Step 1: fork five children. */
    leal (name_child - base)(%esi), %edi
    call fork
    jnz failed
    call fork
    jnz failed
    leal (name_crash - base)(%esi), %edi
    call fork
    jnz failed
    leal (name_priv - base)(%esi), %edi
    call fork
    jnz failed
    leal (name_super - base)(%esi), %edi
    call fork
    jnz failed

    /* Step 2: error returns: unknown module (QErr$MNF), unknown service
     * (QErr$UnkSvc), wrong block edition (QErr$Param). */
    leal (name_missing - base)(%esi), %edi
    call fork
    cmpl $0xDD, %eax
    jne failed
    Q9X_SVC 0x7F, $0, $0, $0, $0
    cmpl $0xD0, %eax
    jne failed
    Q9X_SVCE Q9_SVC_ID, 9, $0, $0, $0, $0
    cmpl $0xE1, %eax
    jne failed

    /* Step 3: Q$Id returns a process ID and the default priority 128. */
    Q9X_SVC Q9_SVC_ID, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl Q9X_FP_PROCID(%ebp), %edx      /* same ID as in the fork record */
    jne failed
    cmpw $128, %cx                      /* low word of word 1: priority */
    jne failed

    /* Step 3a: service 0xE0, registered by the system module q9sysmod
     * with Q$Ssvc: counts its calls and reports our code segment (0x2B
     * = user state). Editions 1-2 are accepted, 3 is not. Q$Ssvc itself
     * is not available to user state. */
    Q9X_SVC 0xE0, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl $1, %edx
    jne failed
    cmpl $0x2B, %ecx
    jne failed
    Q9X_SVCE 0xE0, 2, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl $2, %edx
    jne failed
    Q9X_SVCE 0xE0, 3, $0, $0, $0, $0
    cmpl $0xE1, %eax
    jne failed
    Q9X_SVC Q9_SVC_SSVC, $0, $0, $0, $0
    cmpl $0xD0, %eax
    jne failed
    Q9X_SVC Q9_SVC_FINDPD, $1, $0, $0, $0    /* system state only, too */
    cmpl $0xD0, %eax
    jne failed
    /* Q$Chkmem (block: u32 size, u16 mode, u32 address, u32 process
     * descriptor, 0 = the caller): the own stack may be read and written,
     * the kernel image (no module, not own memory) not even read. */
    subl $Q9X_PB_MAXSIZE, %esp
    movw $Q9_SVC_CHKMEM, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $Q9X_PB_MAXSIZE, Q9X_PB_PARAMSIZE(%esp)
    movl $16, Q9X_CHKMEM_SIZE(%esp)
    movw $3, Q9X_CHKMEM_MODE(%esp)
    movl %esp, Q9X_CHKMEM_ADDR(%esp)    /* the block itself: own stack */
    movl $0, Q9X_CHKMEM_PROC(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    testl %eax, %eax
    jnz chkmem_done
    movw $1, Q9X_CHKMEM_MODE(%esp)
    movl $KERNEL_IMAGE, Q9X_CHKMEM_ADDR(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    cmpl $ERR_BPADDR, %eax
chkmem_done:
    leal Q9X_PB_MAXSIZE(%esp), %esp     /* keeps the flags */
    jne failed

    /* Step 3b: system globals. Q$Getsys reads the tick rate; Q$Setsys
     * changes the maximum age, Q$Getsys sees the new value, then the old
     * one is restored. A wrong size or an offset past the limit fails
     * with QErr$Param. */
    movl $Q9_SVC_GETSYS, %ecx
    movl $OG_TICKS_SEC, %edx
    movl $2, %edi
    xorl %eax, %eax
    call sysvar
    testl %eax, %eax
    jnz failed
    cmpl $100, %edx
    jne failed
    movl $Q9_SVC_GETSYS, %ecx
    movl $OG_MAX_AGE, %edx
    xorl %eax, %eax
    call sysvar
    testl %eax, %eax
    jnz failed
    movl %edx, %ebx                     /* old maximum age */
    movl $Q9_SVC_SETSYS, %ecx
    movl $OG_MAX_AGE, %edx
    movl $300, %eax
    call sysvar
    testl %eax, %eax
    jnz failed
    movl $Q9_SVC_GETSYS, %ecx
    movl $OG_MAX_AGE, %edx
    xorl %eax, %eax
    call sysvar
    cmpl $300, %edx
    jne failed
    movl $Q9_SVC_SETSYS, %ecx
    movl $OG_MAX_AGE, %edx
    movl %ebx, %eax
    call sysvar
    testl %eax, %eax
    jnz failed
    movl $Q9_SVC_GETSYS, %ecx
    movl $OG_TICKS_SEC, %edx
    movl $3, %edi
    xorl %eax, %eax
    call sysvar
    cmpl $0xE1, %eax
    jne failed
    movl $Q9_SVC_GETSYS, %ecx
    movl $0xB14, %edx
    movl $4, %edi
    xorl %eax, %eax
    call sysvar
    cmpl $0xE1, %eax
    jne failed

    /* Step 3c: Q$Cpymem copies 4 bytes "of process 1" (one flat address
     * space); the process ID is not checked, so
     * process 0 works as well; Q$Move is for system state only. */
    subl $8, %esp
    movl %esp, %edi
    movl $0, (%edi)
    leal (msg_start - base)(%esi), %edx
    Q9X_SVC Q9_SVC_CPYMEM, $1, %edx, %edi, $4
    testl %eax, %eax
    jnz failed_cpymem
    cmpl $0x67737973, (%edi)            /* "sysg" */
    jne failed_cpymem
    movl $0, (%edi)
    leal (msg_start - base)(%esi), %edx
    Q9X_SVC Q9_SVC_CPYMEM, $0, %edx, %edi, $4
    testl %eax, %eax
    jnz failed_cpymem
    cmpl $0x67737973, (%edi)
    jne failed_cpymem
    leal (msg_start - base)(%esi), %edx
    Q9X_SVC Q9_SVC_MOVE, %edx, %edi, $4, $0
    cmpl $0xD0, %eax
    jne failed_cpymem
    addl $8, %esp

    /* Step 4: system memory: request 100 bytes, 112 are granted. */
    Q9X_SVC Q9_SVC_SRQMEM, $0, $100, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl $112, %ecx                     /* granted size */
    jne failed
    movl %edx, %edi                     /* block address */
    Q9X_SVC Q9_SVC_SRTMEM, %edi, $112, $0, $0
    testl %eax, %eax
    jnz failed

    /* Step 5: collect all five children and add up their statuses. */
    movl $5, %ebx
    xorl %ebp, %ebp
wait_loop:
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    addl %ecx, %ebp                     /* exit status of the child */
    decl %ebx
    jnz wait_loop
    cmpl $STATUS_SUM, %ebp
    jne failed
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0  /* no child left: QErr$NoChld */
    cmpl $0xE2, %eax
    jne failed
    Q9X_PRINT msg_waited, MSG_WAITED_LEN

    /* Step 6: signal 3 to q9sig: intercept runs, child exits with 7. */
    leal (name_sig - base)(%esi), %edi
    call fork
    jnz failed
    movl %ecx, %ebp                     /* child process ID */
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0 /* let it install the intercept */
    Q9X_SVC Q9_SVC_SEND, %ebp, $3, $0, $0
    testl %eax, %eax
    jnz failed
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl %ebp, %edx
    jne failed
    cmpl $7, %ecx
    jne failed

    /* Step 7: kill signal ends a sleeping q9sig with QErr$PrcAbt. Before,
     * service 93 operations 1/2: nothing to withdraw (QErr$Permit), ask for
     * the wake-up signal at its end (twice: QErr$Permit), withdraw, ask
     * again; after the kill our indefinite sleep ends by that signal. */
    call fork
    jnz failed
    movl %ecx, %ebp
    Q9X_SVC Q9_SVC_WAITPID, %ebp, $0, $0, $2
    cmpl $0xA4, %eax
    jne failed
    Q9X_SVC Q9_SVC_WAITPID, %ebp, $0, $1, $1
    testl %eax, %eax
    jnz failed
    Q9X_SVC Q9_SVC_WAITPID, %ebp, $0, $1, $1
    cmpl $0xA4, %eax
    jne failed
    Q9X_SVC Q9_SVC_WAITPID, %ebp, $0, $0, $2
    testl %eax, %eax
    jnz failed
    Q9X_SVC Q9_SVC_WAITPID, %ebp, $0, $0, $2
    cmpl $0xA4, %eax
    jne failed
    Q9X_SVC Q9_SVC_WAITPID, %ebp, $0, $1, $1
    testl %eax, %eax
    jnz failed
    Q9X_SVC Q9_SVC_SLEEP, $0x80000010, $0, $0, $0   /* 16/256 s = 7 ticks */
    Q9X_SVC Q9_SVC_SEND, %ebp, $0, $0, $0
    testl %eax, %eax
    jnz failed
    Q9X_SVC Q9_SVC_SLEEP, $0, $0, $0, $0 /* ended by the end signal */
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl %ebp, %edx
    jne failed
    cmpl $0xE4, %ecx
    jne failed

    /* Step 8: a signal to a process that is gone fails with QErr$IPrcID. */
    Q9X_SVC Q9_SVC_SEND, %ebp, $3, $0, $0
    cmpl $0xE0, %eax
    jne failed

    /* Step 9: the kernel told the I/O manager (stand-in in q9sysmod)
     * about every fork and exit: 8 forks (sysgo, five children, q9sig
     * twice), 7 exits (all children), all descriptor checks passed. */
    Q9X_SVC 0xE0, $1, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl $8, %edx
    jne failed
    cmpl $7, %ecx                       /* high word: failed checks = 0 */
    jne failed

    /* Step 10: blocking in system state, first with the I/O-manager
     * style lock of q9sysmod, then with a kernel lock (Q$Acqlk). */
    movl $LOCK_ACQUIRE, %ebx
    call lock_scenario
    testl %eax, %eax
    jnz failed
    movl $KLOCK_ACQUIRE, %ebx
    call lock_scenario
    testl %eax, %eax
    jnz failed
    movl $ILOCK_ACQUIRE, %ebx           /* nested INT 0xFF that blocks */
    call lock_scenario
    testl %eax, %eax
    jnz failed

    /* Step 10a: system state is not preempted. q9nopre (ring 0) calls the
     * test service through the service entry of the globals; the service
     * wakes a child of higher priority and sets its end mark afterwards.
     * The child must see the mark with both kinds of nested call. */
    leal (name_nopre - base)(%esi), %edi
    call fork
    jnz failed
    movl %ecx, %ebp                     /* child ID */
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl %ebp, %edx
    jne failed
    testl %ecx, %ecx
    jnz failed

    /* Step 11: events, time, service 24. */
    call event_checks
    testl %eax, %eax
    jnz failed
    call usema_checks
    testl %eax, %eax
    jnz failed
    call mdir_checks
    testl %eax, %eax
    jnz failed

    /* Step 12: names (Q$Prsnam, Q$Cmpnam, Q$Link with a path name),
     * subroutine libraries (Q$Slink) and q9io, which must fail with
     * QErr$UnkSvc because there is no I/O manager in this test. */
    call name_checks
    testl %eax, %eax
    jnz failed
    leal (name_io - base)(%esi), %edi
    call fork
    jnz failed
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    cmpl $0xD0, %ecx
    jne failed

    /* Step 13: services of the shell and of utilities. */
    call info_checks
    testl %eax, %eax
    jnz failed

    /* Step 14: alarms; Q$Chain: q9chain continues as itself with the
     * parameter "x" and ends with status 0x78 under the same ID. */
    call alarm_checks
    testl %eax, %eax
    jnz failed
    leal (name_chain - base)(%esi), %edi
    call fork
    jnz failed
    movl %ecx, %ebp                     /* child ID */
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl %ebp, %edx
    jne failed
    cmpl $0x78, %ecx
    jne failed

    /* Step 15: threads; q9thread ends with 0x44 (its sleeping thread is
     * taken along; threads are never reported as children). */
    leal (name_thread - base)(%esi), %edi
    call fork
    jnz failed
    movl %ecx, %ebp                     /* child ID */
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    cmpl %ebp, %edx
    jne failed
    cmpl $0x44, %ecx
    jne failed

    /* Step 16: signal queue, suspending and activating, linking by
     * module address. */
    call proc_checks
    testl %eax, %eax
    jnz failed

    /* Step 17: debugger interface with q9dbgt and q9sig. */
    call dbg_checks
    testl %eax, %eax
    jnz failed

    Q9X_PRINT msg_done, MSG_DONE_LEN
    Q9X_EXIT $0

failed_cpymem:
    addl $8, %esp
failed:
    Q9X_PRINT msg_error, MSG_ERROR_LEN
    Q9X_EXIT $1

mod_end:
