//-------------------------------------------------------------------------------------------------
// File:         q9iopp.S
//
// Description:  Test module "q9iopp" (user state) for pipes (pipeman with the descriptor "pipe",
//               which has no driver): the parent opens "/pipe", writes a line and reads it back,
//               duplicates the path to path 1 (closing it there first), forks itself as a child
//               ("c") that writes a line to its inherited path 1 and ends, reads that line, forks
//               a second child ("d") that first sleeps and then writes, so that the parent's read
//               waits inside the file manager on the path both share, closes everything and
//               opens the pipe once more. Every step is reported on the kernel console
//               ("q9iopp: <step> <error> <value>"); the exit status is the number of steps
//               reached. Modules: pipeman pipe.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | afoe
// 26-11-27| 0.11| Read that waits for a writer (child "d")                                 | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_CLOSE      152
#define Q9_IO_DUP        156
#define Q9_IO_OPEN       159
#define Q9_IO_READLN     161
#define Q9_IO_WRITLN     165
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define DUP_PATH     12         /* u32 path to duplicate */
#define DUP_NEW      16         /* out: u32 new path number */
#define DUP_SIZE     24
#define RW_PATH      12         /* readln, writln: u32 path number */
#define RW_BUF       16         /* u32 buffer */
#define RW_COUNT     20         /* in/out: u32 byte count */
#define RW_SIZE      24
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define FORK_SIZE    40         /* Q$Fork block */
#define MODE_UPDATE  3          /* read and write */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* pipe path */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_PARAM      48         /* parameter for the child */
#define W_MSG        64         /* report line, 32 bytes */
#define W_BUF        96         /* read buffer, 64 bytes */
#define W_SIZE       160
#define BUF_SIZE     64
#define LATE_TICKS   5          /* child "d" sleeps this long before it writes */

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iopp"
n_pipe:
    .asciz "/pipe"
txt_parent:
    .ascii "q9iopp: parent line\r"
    .equ TXT_PARENT_LEN, . - txt_parent
txt_child:
    .ascii "q9iopp: child line\r"
    .equ TXT_CHILD_LEN, . - txt_child
txt_late:
    .ascii "q9iopp: late child line\r"
    .equ TXT_LATE_LEN, . - txt_late
txt_prefix:
    .ascii "q9iopp: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_wr:     .ascii "writln  "
st_rd:     .ascii "readln  "
st_close1: .ascii "close1  "
st_dup:    .ascii "dup     "
st_fork:   .ascii "fork    "
st_wait:   .ascii "wait    "
st_rdc:    .ascii "readln-c"
st_cwr:    .ascii "c-writln"
st_forkd:  .ascii "fork-d  "
st_rdb:    .ascii "readln-b"
st_waitd:  .ascii "wait-d  "
st_dwr:    .ascii "d-writln"
st_close:  .ascii "close   "
st_reopen: .ascii "reopen  "
hex:       .ascii "0123456789abcdef"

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
// Function:     report
// Description:  Print "q9iopp: <step> <error> <value>" and count the step.
// Parameter:    EAX                              error number of the step
//               EDX                              offset of the step name from "base"
//               ECX                              value shown after the error
// Return:       EAX - the error number of the step; other registers except ECX/EDX kept
//-------------------------------------------------------------------------------------------------
report:
    pushl %eax
    pushl %ebx
    pushl %ebp
    movl %eax, %ebp
    incl W_RESULT(%edi)
    leal W_MSG(%edi), %ebx
    pushl %ecx
    pushl %esi
    pushl %edi
    leal (txt_prefix - base)(%esi), %esi
    movl %ebx, %edi
    movl $TXT_PREFIX_LEN, %ecx
    rep movsb
    popl %edi
    popl %esi
    movl (%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN(%ebx)
    movl 4(%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN + 4(%ebx)
    popl %ecx
    leal TXT_PREFIX_LEN + 8(%ebx), %edx
    movl %ebp, %eax
    call hex2
    movb $' ', (%edx)
    incl %edx
    movl %ecx, %eax
    call hex2
    movb $'\n', (%edx)
    incl %edx
    subl %ebx, %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %ebx, %edx, $0, $0
    popl %ebp
    popl %ebx
    popl %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     hex2
// Description:  Store the low byte of EAX as two hex digits.
// Parameter:    EAX                              value
//               EDX                              destination, advanced by 2
// Return:       Nothing; EAX destroyed
//-------------------------------------------------------------------------------------------------
hex2:
    pushl %ebx
    movl %eax, %ebx
    shrl $4, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, (%edx)
    movl %ebx, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, 1(%edx)
    addl $2, %edx
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     rw
// Description:  Read or write a line through a path.
// Parameter:    EAX                              function code
//               EBX                              path number
//               ECX                              buffer
//               EDX                              byte count
// Return:       EAX - error code; the count is at RW_COUNT(%edi)
//-------------------------------------------------------------------------------------------------
rw:
    movl %ebx, RW_PATH(%edi)
    movl %ecx, RW_BUF(%edi)
    movl %edx, RW_COUNT(%edi)
    movl $RW_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     close
// Description:  Close a path.
// Parameter:    EBX                              path number
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
close:
    movl %ebx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     open_pipe
// Description:  Open "/pipe".
// Parameter:    -
// Return:       EAX - error code; ECX - path number
//-------------------------------------------------------------------------------------------------
open_pipe:
    leal (n_pipe - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    call iocall
    movl OPEN_PATH(%edi), %ecx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     fork_child
// Description:  Fork this module as a child with two paths and a two-byte parameter.
// Parameter:    EAX                              parameter ("c\n" or "d\n" as a word)
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
fork_child:
    movl %eax, W_PARAM(%edi)
    subl $FORK_SIZE, %esp
    movw $Q9_SVC_FORK, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $FORK_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movw $0, Q9X_FORK_PRIORITY(%esp)
    movw $2, Q9X_FORK_PATHS(%esp)
    movl $0, Q9X_FORK_PROCID(%esp)
    leal (mod_name - base)(%esi), %ecx
    movl %ecx, Q9X_FORK_NAME(%esp)
    leal W_PARAM(%edi), %ecx
    movl %ecx, Q9X_FORK_PARAMS(%esp)
    movl $0, Q9X_FORK_MEMSIZE(%esp)
    movl $2, Q9X_FORK_PARSIZE(%esp)
    movl $0, Q9X_FORK_TYLAN(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    addl $FORK_SIZE, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: the child "c" writes a line to path 1, the child "d" does the same
//               after LATE_TICKS ticks; the parent runs the steps described in the file header.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit.
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl %eax, %ebx
    call base
base:
    popl %esi
    subl $W_SIZE, %esp
    movl %esp, %edi
    movl $0, W_RESULT(%edi)
    cmpl $0, Q9X_FP_PARSIZE(%ebx)
    je parent
    movl Q9X_FP_PARAMS(%ebx), %edx
    cmpb $'d', (%edx)
    je child_late
    cmpb $'c', (%edx)
    jne parent

    // child "c": a line to the inherited path 1
    movl $Q9_IO_WRITLN, %eax
    movl $1, %ebx
    leal (txt_child - base)(%esi), %ecx
    movl $TXT_CHILD_LEN, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_cwr - base), %edx
    call report
    jmp done

    // child "d": the parent is already waiting in its read when this line comes
child_late:
    Q9X_SVC Q9_SVC_SLEEP, $LATE_TICKS, $0, $0, $0
    movl $Q9_IO_WRITLN, %eax
    movl $1, %ebx
    leal (txt_late - base)(%esi), %ecx
    movl $TXT_LATE_LEN, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_dwr - base), %edx
    call report
    jmp done

parent:
    call open_pipe
    movl %ecx, W_PATH(%edi)
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz done

    // a line through the pipe and back
    movl $Q9_IO_WRITLN, %eax
    movl W_PATH(%edi), %ebx
    leal (txt_parent - base)(%esi), %ecx
    movl $TXT_PARENT_LEN, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_wr - base), %edx
    call report
    movl $Q9_IO_READLN, %eax
    movl W_PATH(%edi), %ebx
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_rd - base), %edx
    call report

    // the pipe as path 1 (path 1 is closed first when it is open)
    movl $1, %ebx
    call close
    movl %eax, %ecx
    xorl %eax, %eax
    movl $(st_close1 - base), %edx
    call report
    movl W_PATH(%edi), %ecx
    movl %ecx, DUP_PATH(%edi)
    movl $0, DUP_NEW(%edi)
    movl $Q9_IO_DUP, %eax
    movl $DUP_SIZE, %edx
    call iocall
    movl DUP_NEW(%edi), %ecx
    movl $(st_dup - base), %edx
    call report

    // the child writes to its path 1
    movl $0x0A63, %eax                          // "c\n"
    call fork_child
    xorl %ecx, %ecx
    movl $(st_fork - base), %edx
    call report
    testl %eax, %eax
    jnz close_all
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    movl $(st_wait - base), %edx
    call report
    movl $Q9_IO_READLN, %eax
    movl W_PATH(%edi), %ebx
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_rdc - base), %edx
    call report

    // the read waits in the file manager until the late child writes through the same path
    movl $0x0A64, %eax                          // "d\n"
    call fork_child
    xorl %ecx, %ecx
    movl $(st_forkd - base), %edx
    call report
    testl %eax, %eax
    jnz close_all
    movl $Q9_IO_READLN, %eax
    movl W_PATH(%edi), %ebx
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_rdb - base), %edx
    call report
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    movl $(st_waitd - base), %edx
    call report

close_all:
    movl $1, %ebx
    call close
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
    call report
    movl W_PATH(%edi), %ebx
    call close
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
    call report
    call open_pipe
    pushl %ecx
    movl $(st_reopen - base), %edx
    call report
    popl %ebx
    call close
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
