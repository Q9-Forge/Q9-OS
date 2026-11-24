//-------------------------------------------------------------------------------------------------
// File:         q9io.S
//
// Description:  Test module "q9io" (user state): opens the device "/t1" for writing through the
//               I/O manager, writes one line, closes the path and exits with status 0. Any failing
//               step ends the process with that step's error code (0xD0 when no I/O manager is
//               installed) after reporting the step on the kernel console. With parameters
//               "program args" it then runs that program with stdin, stdout and stderr on "/t1".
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

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_CLOSE      152
#define Q9_IO_OPEN       159
#define Q9_IO_WRITE      164
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define WRITE_PATH   12         /* u32 path number */
#define WRITE_BUF    16         /* u32 buffer */
#define WRITE_COUNT  20         /* in/out: u32 byte count */
#define WRITE_SIZE   24
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_UPDATE  3          /* read and write access */
#define BLOCK        32
#define FORK_SIZE    40         /* Q$Fork block */

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9io"
dev_name:
    .asciz "/t1"
msg_line:
    .ascii "q9io: hello through SCF\n"
    .equ MSG_LINE_LEN, . - msg_line
msg_open:
    .ascii "q9io: open failed\n"
    .equ MSG_OPEN_LEN, . - msg_open
msg_write:
    .ascii "q9io: write failed\n"
    .equ MSG_WRITE_LEN, . - msg_write
msg_close:
    .ascii "q9io: close failed\n"
    .equ MSG_CLOSE_LEN, . - msg_close

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     iocall
// Description:  Issue an I/O call with the block at EDI.
// Parameter:    EAX                              function code
//               EDX                              block size
//               EDI                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
iocall:
    movw %ax, Q9X_PB_CODE(%edi)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%edi)
    movl $0, Q9X_PB_ERROR(%edi)
    movl %edx, Q9X_PB_PARAMSIZE(%edi)
    movl %edi, %eax
    movl %edi, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%edi), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     open_t1
// Description:  Open "/t1" for writing (and reading, for a program's stdin).
// Parameter:    EDI                              block area
//               ESI                              run address of "base"
// Return:       EAX - error code; the path number is at OPEN_PATH(%edi)
//-------------------------------------------------------------------------------------------------
open_t1:
    leal (dev_name - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     run_program
// Description:  Fork the program named by the first word of our parameters with the rest of them
//               and three inherited paths, then wait for it.
// Parameter:    EBX                              fork parameter record of q9io
// Return:       EAX - exit status of the program, or the fork error | 0x10000
//-------------------------------------------------------------------------------------------------
run_program:
    pushl %esi
    pushl %ebp
    movl Q9X_FP_PARAMS(%ebx), %edx      /* "name rest..." */
    movl %edx, %ecx
rp_word:
    movb (%ecx), %al
    testb %al, %al
    jz rp_args
    cmpb $' ', %al
    je rp_args
    incl %ecx
    jmp rp_word
rp_args:
    cmpb $' ', (%ecx)
    jne rp_size
    incl %ecx
    jmp rp_args
rp_size:
    movl %ecx, %esi                     /* parameters of the program */
    subl %edx, %ecx
    movl Q9X_FP_PARSIZE(%ebx), %ebp
    subl %ecx, %ebp                     /* their size */
    subl $FORK_SIZE, %esp
    movw $Q9_SVC_FORK, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $FORK_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movw $0, Q9X_FORK_PRIORITY(%esp)
    movw $3, Q9X_FORK_PATHS(%esp)
    movl $0, Q9X_FORK_PROCID(%esp)
    movl %edx, Q9X_FORK_NAME(%esp)
    movl %esi, Q9X_FORK_PARAMS(%esp)
    movl $0, Q9X_FORK_MEMSIZE(%esp)
    movl %ebp, Q9X_FORK_PARSIZE(%esp)
    movl $0, Q9X_FORK_TYLAN(%esp)       /* type/language, orphan flag */
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    addl $FORK_SIZE, %esp
    testl %eax, %eax
    jnz rp_failed
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    movl %ecx, %eax                     /* exit status */
    jmp rp_done
rp_failed:
    orl $0x10000, %eax
rp_done:
    popl %ebp
    popl %esi
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (position independent, ESI = run address of "base"). Without
//               parameters it writes one line to "/t1"; with "program args" it also runs the
//               program on three paths to "/t1".
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit (0, the program's status or the error of the failing
//               step).
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl %eax, %ebx                     /* fork parameter record */
    call base
base:
    popl %esi
    subl $BLOCK, %esp
    movl %esp, %edi

    call open_t1
    testl %eax, %eax
    jnz open_failed
    movl OPEN_PATH(%edi), %ebp          /* path number */

    movl %ebp, WRITE_PATH(%edi)
    leal (msg_line - base)(%esi), %edx
    movl %edx, WRITE_BUF(%edi)
    movl $MSG_LINE_LEN, WRITE_COUNT(%edi)
    movl $Q9_IO_WRITE, %eax
    movl $WRITE_SIZE, %edx
    call iocall
    testl %eax, %eax
    jnz write_failed

    /* With a program name as parameter ("echo ..."): open two more
     * paths (the first open got path 0: stdin, stdout, stderr), run the
     * program with the rest of the parameters and these three paths,
     * and end with its exit status. */
    cmpl $0, Q9X_FP_PARSIZE(%ebx)
    je no_program
    call open_t1
    testl %eax, %eax
    jnz open_failed
    call open_t1
    testl %eax, %eax
    jnz open_failed
    call run_program
    movl %eax, %ebx                     /* status of the program */
    jmp close_path
no_program:
    xorl %ebx, %ebx

close_path:
    movl %ebp, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    testl %eax, %eax
    jnz close_failed
    Q9X_EXIT %ebx

open_failed:
    movl %eax, %ebx
    Q9X_PRINT msg_open, MSG_OPEN_LEN
    Q9X_EXIT %ebx
write_failed:
    movl %eax, %ebx
    Q9X_PRINT msg_write, MSG_WRITE_LEN
    Q9X_EXIT %ebx
close_failed:
    movl %eax, %ebx
    Q9X_PRINT msg_close, MSG_CLOSE_LEN
    Q9X_EXIT %ebx

mod_end:
