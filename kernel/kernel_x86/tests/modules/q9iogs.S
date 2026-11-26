//-------------------------------------------------------------------------------------------------
// File:         q9iogs.S
//
// Description:  Test module "q9iogs" (user state) for status codes that do not depend on the file
//               manager: on a path to "/t1" (SCF) and on a file created on "/r0" (rbf) it asks
//               Q$GetStt for the device name (SS_DEVNAME; the parameter points to a block with the
//               buffer address, the first two characters are shown), the device options (SS_DEVOPT), the
//               logical unit options (SS_LUOPT), size, position, ready and end of file. Each answer
//               is reported with its error and a value (first character, returned size or the low
//               byte of the result); comparing the existing I/O manager with ours shows which
//               codes the I/O manager answers itself. Modules: scf picsub sc16550 t1 rbf ram r0.
//               The exit status is the number of steps reached.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_CLOSE      152
#define Q9_IO_CREATE     153
#define Q9_IO_DELETE     154
#define Q9_IO_GETSTAT    157
#define Q9_IO_OPEN       159
#define OPEN_NAME    12         /* open, create, delete: u32 name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define CREATE_PERM  22         /* create: u32 permissions */
#define CREATE_INIT  26         /* create: u32 initial size */
#define CREATE_SIZE  30
#define DELETE_SIZE  18
#define STT_PATH     12         /* getstat: u32 path number */
#define STT_CODE     16         /* u16 status code */
#define STT_PARAM    18         /* u32 parameter of the code */
#define STT_SIZE     22
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_UPDATE  3          /* read and write */
#define PERM_RW      0x0303     /* owner and public read and write */
#define SS_READY     0x01
#define SS_SIZE      0x02
#define SS_POS       0x05
#define SS_EOF       0x06
#define SS_DEVNAME   0x0E
#define SS_DEVOPT    0x79
#define SS_LUOPT     0x80
#define OPT_BUF      128        /* buffer for options */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* path of the current device */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_OPTPB      48         /* option block: u32 size, u32 buffer */
#define W_WORD       56         /* u32 result of size, position, ready */
#define W_MSG        64         /* report line, 32 bytes */
#define W_BUF        96         /* buffer, 128 bytes */
#define W_SIZE       224

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iogs"
n_t1:
    .asciz "/t1"
n_file:
    .asciz "/r0/q9gs"
txt_prefix:
    .ascii "q9iogs: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_devnm:  .ascii "devname "
st_devnm2: .ascii "devname2"
st_devopt: .ascii "devopt  "
st_luopt:  .ascii "luopt   "
st_size:   .ascii "size    "
st_pos:    .ascii "pos     "
st_ready:  .ascii "ready   "
st_eof:    .ascii "eof     "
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
// Description:  Print "q9iogs: <step> <error> <value>" and count the step.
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
// Function:     getstat
// Description:  Q$GetStt on W_PATH.
// Parameter:    ECX                              status code
//               EDX                              parameter
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
getstat:
    movw %cx, STT_CODE(%edi)
    movl %edx, STT_PARAM(%edi)
    movl W_PATH(%edi), %edx
    movl %edx, STT_PATH(%edi)
    movl $Q9_IO_GETSTAT, %eax
    movl $STT_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     options
// Description:  Q$GetStt with an option block {size, buffer} of OPT_BUF bytes, reported with the
//               size returned.
// Parameter:    ECX                              status code
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
options:
    pushl %edx
    movl $OPT_BUF, W_OPTPB(%edi)
    leal W_BUF(%edi), %edx
    movl %edx, W_OPTPB + 4(%edi)
    leal W_OPTPB(%edi), %edx
    call getstat
    movl W_OPTPB(%edi), %ecx
    popl %edx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     word
// Description:  Q$GetStt with a pointer to a u32 result, reported with its low byte.
// Parameter:    ECX                              status code
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
word:
    pushl %edx
    movl $0, W_WORD(%edi)
    leal W_WORD(%edi), %edx
    call getstat
    movl W_WORD(%edi), %ecx
    popl %edx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     all_codes
// Description:  Ask all status codes on W_PATH.
// Parameter:    -
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
all_codes:
    // SS_DEVNAME: the parameter points to a block with the buffer address
    movb $0, W_BUF + 4(%edi)
    leal W_BUF + 4(%edi), %edx
    movl %edx, W_BUF(%edi)
    movl $SS_DEVNAME, %ecx
    leal W_BUF(%edi), %edx
    call getstat
    movzbl W_BUF + 4(%edi), %ecx
    movl $(st_devnm - base), %edx
    call report
    movzbl W_BUF + 5(%edi), %ecx
    movl $(st_devnm2 - base), %edx
    call report
    movl $SS_DEVOPT, %ecx
    movl $(st_devopt - base), %edx
    call options
    movl $SS_LUOPT, %ecx
    movl $(st_luopt - base), %edx
    call options
    movl $SS_SIZE, %ecx
    movl $(st_size - base), %edx
    call word
    movl $SS_POS, %ecx
    movl $(st_pos - base), %edx
    call word
    movl $SS_READY, %ecx
    movl $(st_ready - base), %edx
    call word
    movl $SS_EOF, %ecx
    xorl %edx, %edx
    call getstat
    xorl %ecx, %ecx
    movl $(st_eof - base), %edx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     close
// Description:  Close W_PATH and report it.
// Parameter:    -
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
close:
    movl W_PATH(%edi), %edx
    movl %edx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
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

    // SCF: /t1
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
    jnz rbf
    call all_codes
    call close

    // rbf: a new file on /r0
rbf:
    leal (n_file - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $PERM_RW, CREATE_PERM(%edi)
    movl $0, CREATE_INIT(%edi)
    movl $Q9_IO_CREATE, %eax
    movl $CREATE_SIZE, %edx
    call iocall
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz done
    call all_codes
    call close
    leal (n_file - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $Q9_IO_DELETE, %eax
    movl $DELETE_SIZE, %edx
    call iocall
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
