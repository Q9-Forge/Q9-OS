//-------------------------------------------------------------------------------------------------
// File:         q9iot.S
//
// Description:  Test module "q9iot" (user state) for the path services of the I/O manager on
//               "/t1": open, Q$Dup, write a line through the duplicate, read and write back the
//               path options (Q$GetStt/Q$SetStt with the path option code), read a line, read three
//               bytes, close both paths. Every step is reported on the kernel console with its
//               error number ("q9iot: <step> 00"); the process ends with the error number of the
//               first failing step, 0 when all steps pass. Input comes from COM1 (Q9X_INPUT).
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-26| 0.11| Path option buffer of 420 bytes, the size of the SCF path options        | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_CLOSE      152
#define Q9_IO_DUP        156
#define Q9_IO_GETSTAT    157
#define Q9_IO_OPEN       159
#define Q9_IO_READ       160
#define Q9_IO_READLN     161
#define Q9_IO_SETSTAT    163
#define Q9_IO_WRITE      164
#define Q9_IO_WRITLN     165
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define DUP_PATH     12         /* u32 path to duplicate */
#define DUP_NEW      16         /* out: u32 new path number */
#define DUP_SIZE     24
#define RW_PATH      12         /* read, readln, write, writln: u32 path number */
#define RW_BUF       16         /* u32 buffer */
#define RW_COUNT     20         /* in/out: u32 byte count */
#define RW_SIZE      24
#define STT_PATH     12         /* getstat, setstat: u32 path number */
#define STT_CODE     16         /* u16 status code */
#define STT_PARAM    18         /* u32 parameter block of the code */
#define STT_SIZE     22
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_UPDATE  3          /* read and write access */
#define SS_PATHOPT   0x00       /* status code: path options */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH1      40         /* path from Q$Open */
#define W_PATH2      44         /* path from Q$Dup */
#define W_RESULT     48         /* error of the first failing step */
#define W_OPTPB      52         /* option block: u32 size, u32 buffer */
#define W_MSG        64         /* report line, 32 bytes */
#define W_BUF        96         /* read buffer, 64 bytes */
#define W_OPT        160        /* path options, 512 bytes */
#define W_SIZE       672
/* Size of the SCF path options (scf_path_opts). SCF rejects a smaller buffer with QErr$Param
   (it needs at least 0x1A2 bytes) and writes the copied size back into the option block. */
#define OPT_SIZE     420

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iot"
dev_name:
    .asciz "/t1"
txt_line:
    .ascii "q9iot: writln through dup\r"
    .equ TXT_LINE_LEN, . - txt_line
txt_prefix:
    .ascii "q9iot: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_dup:    .ascii "dup     "
st_writln: .ascii "writln  "
st_gsopt:  .ascii "getstat "
st_ssopt:  .ascii "setstat "
st_readln: .ascii "readln  "
st_echo:   .ascii "write   "
st_read:   .ascii "read    "
st_close2: .ascii "close2  "
st_close1: .ascii "close1  "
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
// Description:  Print "q9iot: <step> <error> <value>" on the kernel console and keep the first
//               error as the exit status.
// Parameter:    EAX                              error number of the step
//               EDX                              offset of the step name from "base"
//               ECX                              value shown after the error (count, path)
//               ESI                              run address of "base"
// Return:       EAX - the error number of the step; other registers except ECX/EDX kept
//-------------------------------------------------------------------------------------------------
report:
    pushl %eax
    pushl %ebx
    pushl %ebp
    movl %eax, %ebp
    cmpl $0, W_RESULT(%edi)
    jne rep_text
    movl %eax, W_RESULT(%edi)
rep_text:
    leal W_MSG(%edi), %ebx
    pushl %ecx
    pushl %esi
    pushl %edi
    leal (txt_prefix - base)(%esi), %esi        // "q9iot: "
    movl %ebx, %edi
    movl $TXT_PREFIX_LEN, %ecx
    rep movsb
    popl %edi
    popl %esi
    movl (%esi, %edx), %eax                     // step name, 8 characters
    movl %eax, TXT_PREFIX_LEN(%ebx)
    movl 4(%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN + 4(%ebx)
    popl %ecx
    leal TXT_PREFIX_LEN + 8(%ebx), %edx
    movl %ebp, %eax
    call hex2                                   // error
    movb $' ', (%edx)
    incl %edx
    movl %ecx, %eax
    call hex2                                   // value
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
// Description:  Read or write through a path with a buffer and a count.
// Parameter:    EAX                              function code
//               EBX                              path number
//               ECX                              buffer
//               EDX                              byte count
// Return:       EAX - error code; the transferred count is at RW_COUNT(%edi)
//-------------------------------------------------------------------------------------------------
rw:
    movl %ebx, RW_PATH(%edi)
    movl %ecx, RW_BUF(%edi)
    movl %edx, RW_COUNT(%edi)
    movl $RW_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     options
// Description:  Get or set the path options of path 1 through the option block in the work area.
// Parameter:    EAX                              Q9_IO_GETSTAT or Q9_IO_SETSTAT
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
options:
    movl $OPT_SIZE, W_OPTPB(%edi)
    leal W_OPT(%edi), %edx
    movl %edx, W_OPTPB + 4(%edi)
    movl W_PATH1(%edi), %edx
    movl %edx, STT_PATH(%edi)
    movw $SS_PATHOPT, STT_CODE(%edi)
    leal W_OPTPB(%edi), %edx
    movl %edx, STT_PARAM(%edi)
    movl $STT_SIZE, %edx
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
// Function:     mod_entry
// Description:  Process entry: run all steps, report each one and end with the first error.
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

    // open
    leal (dev_name - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    call iocall
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH1(%edi)
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz done

    // dup
    movl W_PATH1(%edi), %ecx
    movl %ecx, DUP_PATH(%edi)
    movl $0, DUP_NEW(%edi)
    movl $Q9_IO_DUP, %eax
    movl $DUP_SIZE, %edx
    call iocall
    movl DUP_NEW(%edi), %ecx
    movl %ecx, W_PATH2(%edi)
    movl $(st_dup - base), %edx
    call report
    testl %eax, %eax
    jnz close_1

    // writln through the duplicate
    movl $Q9_IO_WRITLN, %eax
    movl W_PATH2(%edi), %ebx
    leal (txt_line - base)(%esi), %ecx
    movl $TXT_LINE_LEN, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_writln - base), %edx
    call report

    // path options: read them and write them back unchanged
    movl $Q9_IO_GETSTAT, %eax
    call options
    movl W_OPTPB(%edi), %ecx
    movl $(st_gsopt - base), %edx
    call report
    testl %eax, %eax
    jnz no_setstat
    movl $Q9_IO_SETSTAT, %eax
    call options
    xorl %ecx, %ecx
    movl $(st_ssopt - base), %edx
    call report
no_setstat:

    // readln from the first path, written back through the duplicate
    movl $Q9_IO_READLN, %eax
    movl W_PATH1(%edi), %ebx
    leal W_BUF(%edi), %ecx
    movl $64, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_readln - base), %edx
    call report
    testl %eax, %eax
    jnz no_echo
    movl $Q9_IO_WRITE, %eax
    movl W_PATH2(%edi), %ebx
    leal W_BUF(%edi), %ecx
    movl RW_COUNT(%edi), %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_echo - base), %edx
    call report
no_echo:

    // read three bytes
    movl $Q9_IO_READ, %eax
    movl W_PATH1(%edi), %ebx
    leal W_BUF(%edi), %ecx
    movl $3, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_read - base), %edx
    call report

    // close the duplicate, then the first path
    movl W_PATH2(%edi), %ebx
    call close
    xorl %ecx, %ecx
    movl $(st_close2 - base), %edx
    call report
close_1:
    movl W_PATH1(%edi), %ebx
    call close
    xorl %ecx, %ecx
    movl $(st_close1 - base), %edx
    call report
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
