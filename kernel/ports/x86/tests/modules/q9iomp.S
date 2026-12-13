//-------------------------------------------------------------------------------------------------
// File:         q9iomp.S
//
// Description:  Test module "q9iomp" (user state) for the buffer checks (Q$Chkmem) behind the I/O
//               services: on "/t1" it writes a line from its own module (allowed) and from the
//               kernel image (refused), reads a line into its stack (allowed) and into its own
//               module code (refused: only data modules may be written), reads the path options
//               into the kernel image (refused by SCF) and copies its I/O process descriptor into
//               its own module text (Q$CIOProc: refused by our I/O manager; the existing one does
//               not check this buffer and overwrites the text). Every step is reported on the kernel console ("q9iomp: <step>
//               <error> <value>"); the exit status is the number of steps reached. Input comes
//               from COM1 (Q9X_INPUT).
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

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_CIOPROC    141
#define Q9_IO_CLOSE      152
#define Q9_IO_GETSTAT    157
#define Q9_IO_OPEN       159
#define Q9_IO_READLN     161
#define Q9_IO_WRITLN     165
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define RW_PATH      12         /* readln, writln: u32 path number */
#define RW_BUF       16         /* u32 buffer */
#define RW_COUNT     20         /* in/out: u32 byte count */
#define RW_SIZE      24
#define STT_PATH     12         /* getstat: u32 path number */
#define STT_CODE     16         /* u16 status code */
#define STT_PARAM    18         /* u32 parameter of the code */
#define STT_SIZE     22
#define CIOP_PROC    12         /* cioproc: u32 process ID */
#define CIOP_BUFFER  16         /* u32 buffer for the copy */
#define CIOP_COUNT   20         /* u32 bytes wanted */
#define CIOP_SIZE    24
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_UPDATE  3          /* read and write */
#define SS_PATHOPT   0x00       /* status code: path options */
#define KERNEL_IMAGE 0x00100000 /* start of the kernel image (1 MiB) */
#define OPT_SIZE     420        /* SCF path options (see q9iot) */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* path to /t1 */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_OPTPB      48         /* option block: u32 size, u32 buffer */
#define W_PROCID     56         /* own process ID */
#define W_MSG        64         /* report line, 32 bytes */
#define W_BUF        96         /* read buffer, 64 bytes */
#define W_SIZE       160
#define BUF_SIZE     64

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iomp"
n_t1:
    .asciz "/t1"
txt_line:
    .ascii "q9iomp: line from the module\r"
    .equ TXT_LINE_LEN, . - txt_line
txt_prefix:
    .ascii "q9iomp: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_wrmod:  .ascii "wr-modul"
st_wrker:  .ascii "wr-kern "
st_rdstk:  .ascii "rd-stack"
st_rdcod:  .ascii "rd-code "
st_optker: .ascii "opt-kern"
st_ciop:   .ascii "ciop-mod"
st_close:  .ascii "close   "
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
// Description:  Print "q9iomp: <step> <error> <value>" and count the step.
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
// Description:  Read or write a line through W_PATH and report it with the count.
// Parameter:    EAX                              function code
//               ECX                              buffer
//               EBX                              byte count
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
rw:
    pushl %edx
    movl W_PATH(%edi), %edx
    movl %edx, RW_PATH(%edi)
    movl %ecx, RW_BUF(%edi)
    movl %ebx, RW_COUNT(%edi)
    movl $RW_SIZE, %edx
    call iocall
    movl RW_COUNT(%edi), %ecx
    popl %edx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: run the steps described in the file header.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit.
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    subl $W_SIZE, %esp
    movl %esp, %edi
    movl $0, W_RESULT(%edi)
    movl Q9X_FP_PROCID(%eax), %edx
    movl %edx, W_PROCID(%edi)

    leal (n_t1 - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    call iocall
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz done

    // write: from the module (read access to a module) and from the kernel image
    movl $Q9_IO_WRITLN, %eax
    leal (txt_line - base)(%esi), %ecx
    movl $TXT_LINE_LEN, %ebx
    movl $(st_wrmod - base), %edx
    call rw
    movl $Q9_IO_WRITLN, %eax
    movl $KERNEL_IMAGE, %ecx
    movl $16, %ebx
    movl $(st_wrker - base), %edx
    call rw

    // read: into the own stack and into the own module code
    movl $Q9_IO_READLN, %eax
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %ebx
    movl $(st_rdstk - base), %edx
    call rw
    movl $Q9_IO_READLN, %eax
    leal (txt_line - base)(%esi), %ecx
    movl $8, %ebx
    movl $(st_rdcod - base), %edx
    call rw

    // path options into the kernel image (SCF checks the option buffer)
    movl $OPT_SIZE, W_OPTPB(%edi)
    movl $KERNEL_IMAGE, W_OPTPB + 4(%edi)
    movl W_PATH(%edi), %edx
    movl %edx, STT_PATH(%edi)
    movw $SS_PATHOPT, STT_CODE(%edi)
    leal W_OPTPB(%edi), %edx
    movl %edx, STT_PARAM(%edi)
    movl $Q9_IO_GETSTAT, %eax
    movl $STT_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_optker - base), %edx
    call report

    // a copy of the I/O process descriptor into the own module text (written last)
    movl W_PROCID(%edi), %edx
    movl %edx, CIOP_PROC(%edi)
    leal (txt_line - base)(%esi), %edx
    movl %edx, CIOP_BUFFER(%edi)
    movl $16, CIOP_COUNT(%edi)
    movl $Q9_IO_CIOPROC, %eax
    movl $CIOP_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_ciop - base), %edx
    call report

    movl W_PATH(%edi), %edx
    movl %edx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
    call report
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
