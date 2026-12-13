//-------------------------------------------------------------------------------------------------
// File:         q9iosv.S
//
// Description:  Test module "q9iosv" (user state) for the service tables of the I/O manager. It
//               opens "/t1" and calls services that the I/O manager offers in system state only
//               (Q$GIOProc, Q$TranPN, Q$GetPD), copies its own I/O process descriptor
//               (Q$CIOProc; process ID 0 is not the caller there), reads the path options through the system path number found in that
//               copy (Q$SGetSt), calls Q$Close with block edition 2 (only Q$Dup accepts it), and
//               forks "q9iol t<n>", which checks Q$TranPN, Q$GIOProc and Q$IODel in system state
//               for this process. Every step is reported on the kernel console with its error
//               number ("q9iosv: <step> <error> <value>"); several steps are expected to fail, so
//               the exit status is the number of the last step reached.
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
#define Q9_IO_GETPD      129
#define Q9_IO_GIOPROC    140
#define Q9_IO_CIOPROC    141
#define Q9_IO_TRANPN     142
#define Q9_IO_SGETSTAT   145
#define Q9_IO_CLOSE      152
#define Q9_IO_OPEN       159
#define OPEN_NAME    12         /* u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define GIOP_PROC    12         /* gioproc: u32 process ID, 0 = caller */
#define GIOP_SIZE    20
#define TRPN_PROC    12         /* tranpn: u32 process ID */
#define TRPN_LOCAL   16         /* u32 local path number */
#define TRPN_SIZE    24
#define GETPD_PATH   12         /* getpd: u32 system path number */
#define GETPD_SIZE   20
#define CIOP_PROC    12         /* cioproc: u32 process ID, 0 = caller */
#define CIOP_BUFFER  16         /* u32 buffer for the copy */
#define CIOP_COUNT   20         /* u32 bytes wanted */
#define CIOP_SIZE    24
#define STT_PATH     12         /* sgetstat: u32 system path number */
#define STT_CODE     16         /* u16 status code */
#define STT_PARAM    18         /* u32 parameter block of the code */
#define STT_SIZE     22
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define FORK_SIZE    40         /* Q$Fork block */
#define MODE_UPDATE  3          /* read and write access */
#define SS_PATHOPT   0x00       /* status code: path options */
#define IOP_SYNC     0x496F496F /* Q9_IoProc.sync ("IoIo") */
#define IOP_PATHS    0x28       /* Q9_IoProc.paths[] */
#define IOP_SIZE     0x14C      /* sizeof(Q9_IoProc) */
#define OPT_SIZE     420        /* SCF path options (see q9iot) */
#define BAD_PATH     31         /* local path number that is not open */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* local path from Q$Open */
#define W_RESULT     44         /* step reached (exit status) */
#define W_SYS        48         /* system path number from the copy */
#define W_PARAM      52         /* parameter for the child: "t<n>" */
#define W_OPTPB      56         /* option block: u32 size, u32 buffer */
#define W_MSG        64         /* report line, 32 bytes */
#define W_IOP        96         /* copy of the I/O process descriptor, 332 bytes */
#define W_OPT        432        /* path options, 420 bytes */
#define W_SIZE       856

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iosv"
dev_name:
    .asciz "/t1"
child_name:
    .asciz "q9iol"
txt_prefix:
    .ascii "q9iosv: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_giop:   .ascii "gioproc "
st_trpn:   .ascii "tranpn  "
st_getpd:  .ascii "getpd   "
st_ciop0:  .ascii "cioproc0"
st_ciop:   .ascii "cioproc "
st_csync:  .ascii "ciosync "
st_sgst:   .ascii "sgetstat"
st_cle2:   .ascii "close-e2"
st_fork:   .ascii "fork-t  "
st_close:  .ascii "close   "
hex:       .ascii "0123456789abcdef"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     iocall
// Description:  Issue an I/O call with the block at EDI (block edition 1).
// Parameter:    EAX                              function code
//               EDX                              block size
//               EDI                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
iocall:
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%edi)
iocall_ed:
    movw %ax, Q9X_PB_CODE(%edi)
    movl $0, Q9X_PB_ERROR(%edi)
    movl %edx, Q9X_PB_PARAMSIZE(%edi)
    movl %edi, %eax
    movl %edi, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%edi), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     report
// Description:  Print "q9iosv: <step> <error> <value>" on the kernel console and count the step.
// Parameter:    EAX                              error number of the step
//               EDX                              offset of the step name from "base"
//               ECX                              value shown after the error
//               ESI                              run address of "base"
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
// Function:     mod_entry
// Description:  Process entry: run the steps described in the file header.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit.
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl %eax, %ebx                             // fork parameter record
    call base
base:
    popl %esi
    subl $W_SIZE, %esp
    movl %esp, %edi
    movl $0, W_RESULT(%edi)
    // parameter for the child: "t<own process ID>"
    movl Q9X_FP_PROCID(%ebx), %edx
    addl $'0', %edx
    shll $8, %edx
    orl $'t', %edx
    orl $0x0A0000, %edx
    movl %edx, W_PARAM(%edi)

    // open "/t1"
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

    // services for system state only
    movl $0, GIOP_PROC(%edi)
    movl $Q9_IO_GIOPROC, %eax
    movl $GIOP_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_giop - base), %edx
    call report
    movl $0, TRPN_PROC(%edi)
    movl W_PATH(%edi), %edx
    movl %edx, TRPN_LOCAL(%edi)
    movl $Q9_IO_TRANPN, %eax
    movl $TRPN_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_trpn - base), %edx
    call report
    movl $1, GETPD_PATH(%edi)
    movl $Q9_IO_GETPD, %eax
    movl $GETPD_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_getpd - base), %edx
    call report

    // Q$CIOProc with process ID 0
    movl $0, CIOP_PROC(%edi)
    leal W_IOP(%edi), %edx
    movl %edx, CIOP_BUFFER(%edi)
    movl $IOP_SIZE, CIOP_COUNT(%edi)
    movl $Q9_IO_CIOPROC, %eax
    movl $CIOP_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_ciop0 - base), %edx
    call report

    // copy of the own I/O process descriptor: system number of the path, sync word
    movl Q9X_FP_PROCID(%ebx), %edx
    movl %edx, CIOP_PROC(%edi)
    leal W_IOP(%edi), %edx
    movl %edx, CIOP_BUFFER(%edi)
    movl $IOP_SIZE, CIOP_COUNT(%edi)
    movl $0, W_IOP + IOP_PATHS(%edi)
    movl $Q9_IO_CIOPROC, %eax
    movl $CIOP_SIZE, %edx
    call iocall
    movl W_PATH(%edi), %ecx
    movl W_IOP + IOP_PATHS(%edi, %ecx, 4), %ecx
    movl %ecx, W_SYS(%edi)
    movl $(st_ciop - base), %edx
    call report
    xorl %ecx, %ecx
    cmpl $IOP_SYNC, W_IOP(%edi)
    jne csync_report
    movl $1, %ecx
csync_report:
    xorl %eax, %eax
    movl $(st_csync - base), %edx
    call report

    // path options through the system path number
    movl $OPT_SIZE, W_OPTPB(%edi)
    leal W_OPT(%edi), %edx
    movl %edx, W_OPTPB + 4(%edi)
    movl W_SYS(%edi), %edx
    movl %edx, STT_PATH(%edi)
    movw $SS_PATHOPT, STT_CODE(%edi)
    leal W_OPTPB(%edi), %edx
    movl %edx, STT_PARAM(%edi)
    movl $Q9_IO_SGETSTAT, %eax
    movl $STT_SIZE, %edx
    call iocall
    movl W_OPTPB(%edi), %ecx
    movl $(st_sgst - base), %edx
    call report

    // block edition 2 for Q$Close (a path that is not open)
    movl $BAD_PATH, CLOSE_PATH(%edi)
    movw $2, Q9X_PB_EDITION(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall_ed
    xorl %ecx, %ecx
    movl $(st_cle2 - base), %edx
    call report

    // system-state checks for this process in the child "q9iol t<n>"
    subl $FORK_SIZE, %esp
    movw $Q9_SVC_FORK, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $FORK_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movw $0, Q9X_FORK_PRIORITY(%esp)
    movw $0, Q9X_FORK_PATHS(%esp)
    movl $0, Q9X_FORK_PROCID(%esp)
    leal (child_name - base)(%esi), %edx
    movl %edx, Q9X_FORK_NAME(%esp)
    leal W_PARAM(%edi), %edx
    movl %edx, Q9X_FORK_PARAMS(%esp)
    movl $0, Q9X_FORK_MEMSIZE(%esp)
    movl $3, Q9X_FORK_PARSIZE(%esp)
    movl $0, Q9X_FORK_TYLAN(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    addl $FORK_SIZE, %esp
    testl %eax, %eax
    jnz fork_report
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
fork_report:
    movl $(st_fork - base), %edx
    call report

    // close the path
    movl W_PATH(%edi), %ebx
    movl %ebx, CLOSE_PATH(%edi)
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
