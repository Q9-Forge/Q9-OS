//-------------------------------------------------------------------------------------------------
// File:         q9iocf.S
//
// Description:  Test module "q9iocf" (user state) for Q$Config with the path table size code
//               (IC_PATHSZ, 1; the parameter points to the number of paths beyond the first 32):
//               it opens "/t1", duplicates the path until Q$Dup fails (the number of duplicates,
//               the error and the last path number are reported, then the size of the extended
//               path table from Q$CIOProc), closes the duplicates, and repeats that after
//               Q$Config with 16, again 16, 8 and 33 extra paths; an unknown code (2) is tried
//               too. Every step is
//               reported on the kernel console ("q9iocf: <step> <error> <value>"); the exit status
//               is the number of steps reached.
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
#define Q9_IO_CIOPROC    141
#define Q9_IO_CLOSE      152
#define Q9_IO_DUP        156
#define Q9_IO_OPEN       159
#define Q9_IO_CONFIG     166
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define DUP_PATH     12         /* u32 path to duplicate */
#define DUP_NEW      16         /* out: u32 new path number */
#define DUP_SIZE     24
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define CONF_CODE    12         /* config: u32 code */
#define CONF_PARAM   16         /* u32 parameter of the code */
#define CONF_SIZE    20
#define CIOP_PROC    12         /* cioproc: u32 process ID */
#define CIOP_BUFFER  16         /* u32 buffer for the copy */
#define CIOP_COUNT   20         /* u32 bytes wanted */
#define CIOP_SIZE    24
#define MODE_UPDATE  3          /* read and write access */
#define IC_PATHSZ    1          /* Q$Config: total path table size of the process */
#define IOP_EXTSZ    0x1E       /* Q9_IoProc.ext_paths (u16) */
#define IOP_EXTTAB   0x13C      /* Q9_IoProc.ext_path_table */
#define IOP_SIZE     0x14C      /* sizeof(Q9_IoProc) */
#define MAX_DUPS     100        /* duplicates tried at most */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* path from Q$Open */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_PROCID     48         /* own process ID */
#define W_VALUE      52         /* number of extra paths for Q$Config */
#define W_LAST       56         /* last duplicate */
#define W_MSG        64         /* report line, 32 bytes */
#define W_IOP        96         /* copy of the I/O process descriptor, 332 bytes */
#define W_SIZE       432

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iocf"
dev_name:
    .asciz "/t1"
txt_prefix:
    .ascii "q9iocf: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_dups:   .ascii "dups    "
st_duperr: .ascii "dup-err "
st_last:   .ascii "dup-last"
st_cf16:   .ascii "cfg-16  "
st_cf8:    .ascii "cfg-8   "
st_cf33:   .ascii "cfg-33  "
st_cfbad:  .ascii "cfg-code"
st_extsz:  .ascii "ext-size"
st_exttab: .ascii "ext-tab "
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
// Description:  Print "q9iocf: <step> <error> <value>" and count the step.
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
// Function:     dup_all
// Description:  Duplicate path W_PATH until Q$Dup fails (at most MAX_DUPS times); report the
//               number of duplicates, the error that ended it and the last path number, then close
//               all duplicates again (they are W_PATH+1 .. W_LAST, the lowest free numbers).
// Parameter:    -
// Return:       Nothing; EAX, EBX, ECX, EDX, EBP destroyed
//-------------------------------------------------------------------------------------------------
dup_all:
    xorl %ebp, %ebp                             // duplicates made
    movl W_PATH(%edi), %edx
    movl %edx, W_LAST(%edi)
    xorl %ebx, %ebx                             // error that ended it
1:
    cmpl $MAX_DUPS, %ebp
    jae 2f
    movl W_PATH(%edi), %edx
    movl %edx, DUP_PATH(%edi)
    movl $0, DUP_NEW(%edi)
    movl $Q9_IO_DUP, %eax
    movl $DUP_SIZE, %edx
    call iocall
    movl %eax, %ebx
    testl %eax, %eax
    jnz 2f
    movl DUP_NEW(%edi), %edx
    movl %edx, W_LAST(%edi)
    incl %ebp
    jmp 1b
2:
    xorl %eax, %eax
    movl %ebp, %ecx
    movl $(st_dups - base), %edx
    call report
    movl %ebx, %eax
    xorl %ecx, %ecx
    movl $(st_duperr - base), %edx
    call report
    xorl %eax, %eax
    movl W_LAST(%edi), %ecx
    movl $(st_last - base), %edx
    call report
    call ext_size
    // close the duplicates
    movl W_LAST(%edi), %ebx
3:
    cmpl W_PATH(%edi), %ebx
    jbe 4f
    movl %ebx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    decl %ebx
    jmp 3b
4:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     ext_size
// Description:  Copy the own I/O process descriptor (Q$CIOProc) and report the size of the
//               extended path table (Q9_IoProc.ext_paths) and whether it has a table.
// Parameter:    -
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
ext_size:
    movl W_PROCID(%edi), %edx
    movl %edx, CIOP_PROC(%edi)
    leal W_IOP(%edi), %edx
    movl %edx, CIOP_BUFFER(%edi)
    movl $IOP_SIZE, CIOP_COUNT(%edi)
    movl $0, W_IOP + IOP_EXTTAB(%edi)
    movw $0, W_IOP + IOP_EXTSZ(%edi)
    movl $Q9_IO_CIOPROC, %eax
    movl $CIOP_SIZE, %edx
    call iocall
    movzwl W_IOP + IOP_EXTSZ(%edi), %ecx
    movl $(st_extsz - base), %edx
    call report
    cmpl $0, W_IOP + IOP_EXTTAB(%edi)
    setne %cl
    movzbl %cl, %ecx
    xorl %eax, %eax
    movl $(st_exttab - base), %edx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     config
// Description:  Q$Config IC_PATHSZ for a number of extra paths (passed through W_VALUE), reported.
// Parameter:    EBX                              number of paths beyond the first 32
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
config:
    pushl %edx
    movl %ebx, W_VALUE(%edi)
    movl $IC_PATHSZ, CONF_CODE(%edi)
    leal W_VALUE(%edi), %edx
    movl %edx, CONF_PARAM(%edi)
    movl $Q9_IO_CONFIG, %eax
    movl $CONF_SIZE, %edx
    call iocall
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
    movl Q9X_FP_PROCID(%eax), %edx
    movl %edx, W_PROCID(%edi)

    leal (dev_name - base)(%esi), %edx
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

    call dup_all
    movl $16, %ebx
    movl $(st_cf16 - base), %edx
    call config
    call dup_all
    movl $16, %ebx
    movl $(st_cf16 - base), %edx
    call config
    movl $8, %ebx
    movl $(st_cf8 - base), %edx
    call config
    movl $33, %ebx
    movl $(st_cf33 - base), %edx
    call config
    call dup_all
    movl $2, CONF_CODE(%edi)
    leal W_VALUE(%edi), %edx
    movl %edx, CONF_PARAM(%edi)
    movl $Q9_IO_CONFIG, %eax
    movl $CONF_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_cfbad - base), %edx
    call report

    movl W_PATH(%edi), %ecx
    movl %ecx, CLOSE_PATH(%edi)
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
