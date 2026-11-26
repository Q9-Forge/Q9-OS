//-------------------------------------------------------------------------------------------------
// File:         q9ioal.S
//
// Description:  Test module "q9ioal" (user state) for the alias list of the I/O manager (Q$Alias,
//               Q$RdAlst): define "/xx" for "/t1" and "/yy" for "/xx", read the list twice
//               (each buffer is shown as hex bytes), read it three times with a buffer of 8 bytes,
//               attach "/xx", open the aliases (also "/XX" and "/xx/abc")
//               and write through them, define "/xx" again with another target, delete aliases
//               (also one that does not exist) and read the list after each change; all aliases
//               are deleted at the end. Every step is reported on the kernel console ("q9ioal:
//               <step> <error> <value>"); the exit status is the number of steps reached.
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
#define Q9_IO_ALIAS      144
#define Q9_IO_ATTACH     150
#define Q9_IO_DETACH     155
#define Q9_IO_RDALST     146
#define Q9_IO_CLOSE      152
#define Q9_IO_OPEN       159
#define Q9_IO_WRITLN     165
#define ALIAS_NAME   12         /* alias: u32 alias name */
#define ALIAS_REAL   16         /* u32 path list it stands for, 0 = delete */
#define ALIAS_SIZE   20
#define RDAL_BUFFER  12         /* rdalst: u32 buffer */
#define RDAL_COUNT   16         /* in/out: u32 size of the buffer / bytes returned */
#define RDAL_SIZE    20
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define RW_PATH      12         /* writln: u32 path number */
#define RW_BUF       16         /* u32 buffer */
#define RW_COUNT     20         /* in/out: u32 byte count */
#define RW_SIZE      24
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_WRITE   2          /* access mode: write */
#define ATT_NAME     12         /* attach: u32 device name */
#define ATT_MODE     16         /* u16 access mode */
#define ATT_DEV      18         /* out: u32 device table entry */
#define ATT_SIZE     22
#define DET_DEV      12         /* detach: u32 device table entry */
#define DET_SIZE     16
#define SMALL_LIST   8          /* small list buffer */
#define DUMP_MAX     24         /* bytes of a list buffer shown */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_LISTSIZE   48         /* buffer size for "list" */
#define W_MSG        64         /* report line, 96 bytes */
#define W_LIST       160        /* list buffer, 256 bytes */
#define W_SIZE       416
#define LIST_SIZE    256

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9ioal"
n_xx:    .asciz "/xx"
n_yy:    .asciz "/yy"
n_zz:    .asciz "/zz"
n_XX:    .asciz "/XX"
n_xxabc: .asciz "/xx/abc"
n_t1:    .asciz "/t1"
n_nul:   .asciz "/nul"
txt_line:
    .ascii "q9ioal: through the alias\r"
    .equ TXT_LINE_LEN, . - txt_line
txt_prefix:
    .ascii "q9ioal: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_defxx:  .ascii "def-xx  "
st_defyy:  .ascii "def-yy  "
st_list1:  .ascii "list1   "
st_list2:  .ascii "list2   "
st_lsm:    .ascii "list-8  "
st_att:    .ascii "att-xx  "
st_opyy:   .ascii "open-yy "
st_opXX:   .ascii "open-XX "
st_opabc:  .ascii "open-abc"
st_wr:     .ascii "writln  "
st_redef:  .ascii "redef-xx"
st_list3:  .ascii "list3   "
st_delxx:  .ascii "del-xx  "
st_list4:  .ascii "list4   "
st_delzz:  .ascii "del-zz  "
st_delyy:  .ascii "del-yy  "
st_list5:  .ascii "list5   "
st_dump:   .ascii "  dump  "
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
// Function:     line_start
// Description:  Start a report line "q9ioal: <step> " in W_MSG.
// Parameter:    EDX                              offset of the step name from "base"
// Return:       EDX - next free position of the line; EAX, ECX destroyed
//-------------------------------------------------------------------------------------------------
line_start:
    pushl %esi
    pushl %edi
    pushl %edx
    leal W_MSG(%edi), %edi
    leal (txt_prefix - base)(%esi), %esi
    movl $TXT_PREFIX_LEN, %ecx
    rep movsb
    popl %edx
    popl %edi
    popl %esi
    movl (%esi, %edx), %eax
    movl %eax, W_MSG + TXT_PREFIX_LEN(%edi)
    movl 4(%esi, %edx), %eax
    movl %eax, W_MSG + TXT_PREFIX_LEN + 4(%edi)
    leal W_MSG + TXT_PREFIX_LEN + 8(%edi), %edx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     line_end
// Description:  End the line at EDX with a newline and print it on the kernel console.
// Parameter:    EDX                              next free position of the line
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
line_end:
    pushl %ebx
    movb $'\n', (%edx)
    incl %edx
    leal W_MSG(%edi), %ebx
    subl %ebx, %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %ebx, %edx, $0, $0
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     report
// Description:  Print "q9ioal: <step> <error> <value>" and count the step.
// Parameter:    EAX                              error number of the step
//               EDX                              offset of the step name from "base"
//               ECX                              value shown after the error
// Return:       EAX - the error number of the step; EBX, EBP kept
//-------------------------------------------------------------------------------------------------
report:
    pushl %eax
    pushl %ecx
    pushl %eax
    incl W_RESULT(%edi)
    call line_start
    popl %eax
    call hex2
    movb $' ', (%edx)
    incl %edx
    popl %eax
    call hex2
    call line_end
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
// Function:     alias
// Description:  Q$Alias.
// Parameter:    EBX                              offset of the alias name from "base"
//               EBP                              offset of the real name, or -1 for none (delete)
// Return:       EAX - error code; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
alias:
    leal (%esi, %ebx), %edx
    movl %edx, ALIAS_NAME(%edi)
    xorl %edx, %edx
    cmpl $-1, %ebp
    je 1f
    leal (%esi, %ebp), %edx
1:
    movl %edx, ALIAS_REAL(%edi)
    movl $Q9_IO_ALIAS, %eax
    movl $ALIAS_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     list
// Description:  Read the alias list (Q$RdAlst) into W_LIST, report error and count, then show the
//               first bytes (at most DUMP_MAX) as hex.
// Parameter:    EDX                              offset of the step name
// Return:       Nothing; EAX, EBX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
list:
    pushl %edx
    movl $0xEEEEEEEE, %eax                      // fill, to see what is written
    movl $(LIST_SIZE / 4), %ecx
    pushl %edi
    leal W_LIST(%edi), %edi
    rep stosl
    popl %edi
    leal W_LIST(%edi), %edx
    movl %edx, RDAL_BUFFER(%edi)
    movl W_LISTSIZE(%edi), %edx
    movl %edx, RDAL_COUNT(%edi)
    movl $Q9_IO_RDALST, %eax
    movl $RDAL_SIZE, %edx
    call iocall
    movl RDAL_COUNT(%edi), %ecx
    popl %edx
    call report
    movl RDAL_COUNT(%edi), %ebx
    cmpl $DUMP_MAX, %ebx
    jbe 1f
    movl $DUMP_MAX, %ebx
1:
    addl $2, %ebx                               // two more bytes after the count
    movl $(st_dump - base), %edx
    call line_start
    xorl %ecx, %ecx
2:
    cmpl %ebx, %ecx
    jae 3f
    movzbl W_LIST(%edi, %ecx), %eax
    call hex2
    incl %ecx
    jmp 2b
3:
    jmp line_end

//-------------------------------------------------------------------------------------------------
// Function:     open_write
// Description:  Open a name for writing, write a line through it and close it.
// Parameter:    EBX                              offset of the name from "base"
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
open_write:
    pushl %edx
    leal (%esi, %ebx), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_WRITE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    call iocall
    popl %edx
    xorl %ecx, %ecx
    call report
    testl %eax, %eax
    jnz 1f
    movl OPEN_PATH(%edi), %ebx
    movl %ebx, RW_PATH(%edi)
    leal (txt_line - base)(%esi), %edx
    movl %edx, RW_BUF(%edi)
    movl $TXT_LINE_LEN, RW_COUNT(%edi)
    movl $Q9_IO_WRITLN, %eax
    movl $RW_SIZE, %edx
    call iocall
    movl %ebx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
1:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     step_alias
// Description:  Q$Alias and report it.
// Parameter:    EBX, EBP                         as alias
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
step_alias:
    pushl %edx
    call alias
    popl %edx
    xorl %ecx, %ecx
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
    movl $LIST_SIZE, W_LISTSIZE(%edi)

    movl $(n_xx - base), %ebx
    movl $(n_t1 - base), %ebp
    movl $(st_defxx - base), %edx
    call step_alias
    movl $(n_yy - base), %ebx
    movl $(n_xx - base), %ebp
    movl $(st_defyy - base), %edx
    call step_alias
    movl $(st_list1 - base), %edx
    call list
    movl $(st_list2 - base), %edx
    call list
    movl $SMALL_LIST, W_LISTSIZE(%edi)
    movl $(st_lsm - base), %edx
    call list
    movl $(st_lsm - base), %edx
    call list
    movl $(st_lsm - base), %edx
    call list
    movl $LIST_SIZE, W_LISTSIZE(%edi)

    // Q$Attach through an alias (detached again when it worked)
    leal (n_xx - base)(%esi), %edx
    movl %edx, ATT_NAME(%edi)
    movw $MODE_WRITE, ATT_MODE(%edi)
    movl $0, ATT_DEV(%edi)
    movl $Q9_IO_ATTACH, %eax
    movl $ATT_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_att - base), %edx
    call report
    testl %eax, %eax
    jnz 1f
    movl ATT_DEV(%edi), %edx
    movl %edx, DET_DEV(%edi)
    movl $Q9_IO_DETACH, %eax
    movl $DET_SIZE, %edx
    call iocall
1:

    movl $(n_yy - base), %ebx
    movl $(st_opyy - base), %edx
    call open_write
    movl $(n_XX - base), %ebx
    movl $(st_opXX - base), %edx
    call open_write
    movl $(n_xxabc - base), %ebx
    movl $(st_opabc - base), %edx
    call open_write

    movl $(n_xx - base), %ebx
    movl $(n_nul - base), %ebp
    movl $(st_redef - base), %edx
    call step_alias
    movl $(st_list3 - base), %edx
    call list

    movl $(n_xx - base), %ebx
    movl $-1, %ebp
    movl $(st_delxx - base), %edx
    call step_alias
    movl $(st_list4 - base), %edx
    call list
    movl $(n_zz - base), %ebx
    movl $-1, %ebp
    movl $(st_delzz - base), %edx
    call step_alias
    movl $(n_yy - base), %ebx
    movl $-1, %ebp
    movl $(st_delyy - base), %edx
    call step_alias
    movl $(st_list5 - base), %edx
    call list

    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
