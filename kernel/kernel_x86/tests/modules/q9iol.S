//-------------------------------------------------------------------------------------------------
// File:         q9iol.S
//
// Description:  Test module "q9iol" (system state) for the path locking of the I/O manager. In
//               system state the I/O services take system path numbers. The parent opens "/t1" and
//               forks itself as a child with the parameter "c<n>" (n = the system path number); the
//               child reads a line from that path, and SCF keeps it waiting until input arrives on
//               COM1. Meanwhile the parent looks at the path descriptor (Q$GetPD) and reports the
//               owner of the path lock, the process using the path and the device locks, writes a
//               line (through the same path, or with the parameter "s" through a second path of its
//               own), waits for the child and looks at the path again when no call is running.
//               With the parameter "t<n>" (forked by q9iosv) it checks instead, for the user-state
//               process n, the system-state services Q$TranPN (its path 0 and a path that is not
//               open), Q$GIOProc and Q$IODel (for "scf", which a device uses, and for itself), and
//               reports the process in Q9_DevList.cur_process of /t1 after each of Q$Attach,
//               Q$Detach, Q$Open and Q$Close of its own.
//               Every step is reported on the kernel console ("q9iol: <step> <error> <value>"); the
//               process ends with the error number of the first failing step, 0 when all pass.
//               Input comes from COM1 (Q9X_INPUT, sent after Q9X_INPUT_DELAY seconds).
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | afoe
// 26-11-26| 0.11| Mode "t<n>": Q$TranPN, Q$GIOProc and Q$IODel in system state            | afoe
// 26-11-26| 0.12| Mode "t<n>": Q9_DevList.cur_process after attach, detach, open, close  | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_GETPD      129
#define Q9_IO_ATTACH     150
#define Q9_IO_DETACH     155
#define Q9_IO_IODEL      130
#define Q9_IO_GIOPROC    140
#define Q9_IO_TRANPN     142
#define Q9_IO_CLOSE      152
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
#define GETPD_PATH   12         /* getpd: u32 system path number */
#define GETPD_PD     16         /* out: u32 path descriptor */
#define GETPD_SIZE   20
#define TRPN_PROC    12         /* tranpn: u32 process ID */
#define TRPN_LOCAL   16         /* u32 local path number */
#define TRPN_SYS     20         /* out: u32 system path number */
#define TRPN_SIZE    24
#define GIOP_PROC    12         /* gioproc: u32 process ID */
#define GIOP_IOP     16         /* out: u32 I/O process descriptor */
#define GIOP_SIZE    20
#define IODEL_MODULE 12         /* iodel: u32 module header */
#define IODEL_SIZE   16
#define ATT_NAME     12         /* attach: u32 device name */
#define ATT_MODE     16         /* u16 access mode */
#define ATT_DEV      18         /* out: u32 device table entry */
#define ATT_SIZE     22
#define DET_DEV      12         /* detach: u32 device table entry */
#define DET_SIZE     16
#define IOP_SYNC     0x496F496F /* Q9_IoProc.sync ("IoIo") */
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define FORK_SIZE    40         /* Q$Fork block */
#define MODE_UPDATE  3          /* read and write access */
#define SLEEP_TICKS  50         /* time for the child to start waiting in SCF */

/* Fields of the I/O structures (include/q9io_x86.h). */
#define PD_DEV       0x04       /* Q9_PathCom.dev */
#define PD_CPROC     0x1C       /* Q9_PathCom.cur_process */
#define PD_LOCKOWN   0x30       /* Q9_PathCom.lock.owner */
#define PD_STATE     0x40       /* Q9_PathCom.state */
#define PD_CALLBACK  0x44       /* Q9_PathCom.callback */
#define DEV_LOCKID   0x34       /* Q9_DevList.lock_id */
#define DEV_LOCKOWN  0x3C       /* Q9_DevList.lock.owner */
#define DEV_CPROC    0x48       /* Q9_DevList.cur_process */
#define LOCK_OWNER   0x04       /* Q9_Lock.owner */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* system path from Q$Open, read by the child */
#define W_RESULT     44         /* error of the first failing step */
#define W_PD         48         /* its path descriptor */
#define W_WPATH      52         /* path the parent writes through */
#define W_PARAM      56         /* parameter for the child: "c<n>" */
#define W_DEV        60         /* t<n>: device table entry of /t1 */
#define W_MSG        64         /* report line, 32 bytes */
#define W_BUF        96         /* read buffer, 64 bytes */
#define W_SIZE       160
#define BUF_SIZE     64

    Q9X_MODHDR 1, 1, 0xA0, 0, 1, 0, 4096

mod_name:
    .asciz "q9iol"
dev_name:
    .asciz "/t1"
scf_name:
    .asciz "scf"
txt_line:
    .ascii "q9iol: parent writes\r"
    .equ TXT_LINE_LEN, . - txt_line
txt_prefix:
    .ascii "q9iol: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each; "look" reports two names in a row
st_open:   .ascii "open    "
st_open2:  .ascii "open2   "
st_fork:   .ascii "fork    "
st_getpd:  .ascii "getpd   "
st_pdlock: .ascii "pdlock  "
st_pdproc: .ascii "pdcproc "
st_dvlock: .ascii "devlock "
st_dvlid:  .ascii "devlid  "
st_dvproc: .ascii "devcproc"
st_state:  .ascii "pdstate "
st_cb:     .ascii "callback"
st_writln: .ascii "writln  "
st_wait:   .ascii "wait    "
st_idlelk: .ascii "idlelock"
st_idlepr: .ascii "idlecpro"
st_close:  .ascii "close   "
st_child:  .ascii "c-readln"
st_trpn:   .ascii "t-tranpn"
st_trp5:   .ascii "t-tranp5"
st_giop:   .ascii "t-giopro"
st_iodel:  .ascii "t-iodel "
st_iodelo: .ascii "t-iodelo"
st_dcp1:   .ascii "t-devcp1"
st_tatt:   .ascii "t-attach"
st_dcp2:   .ascii "t-devcp2"
st_tdet:   .ascii "t-detach"
st_dcp3:   .ascii "t-devcp3"
st_topen:  .ascii "t-open  "
st_dcp4:   .ascii "t-devcp4"
st_tclose: .ascii "t-close "
st_dcp5:   .ascii "t-devcp5"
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
// Description:  Print "q9iol: <step> <error> <value>" on the kernel console and keep the first
//               error as the exit status.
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
    cmpl $0, W_RESULT(%edi)
    jne rep_text
    movl %eax, W_RESULT(%edi)
rep_text:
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
// Return:       EAX - error code; the transferred count is at RW_COUNT(%edi)
//-------------------------------------------------------------------------------------------------
rw:
    movl %ebx, RW_PATH(%edi)
    movl %ecx, RW_BUF(%edi)
    movl %edx, RW_COUNT(%edi)
    movl $RW_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     open_t1
// Description:  Open "/t1" for reading and writing.
// Parameter:    -
// Return:       EAX - error code; ECX - path number
//-------------------------------------------------------------------------------------------------
open_t1:
    leal (dev_name - base)(%esi), %edx
    movl %edx, OPEN_NAME(%edi)
    movw $MODE_UPDATE, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    call iocall
    movl OPEN_PATH(%edi), %ecx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     look
// Description:  Report the owner of the path lock and the process using the path.
// Parameter:    EDX                              offset of the first of two step names
// Return:       Nothing; EAX, EBX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
look:
    movl W_PD(%edi), %ebx
    pushl %edx
    xorl %eax, %eax
    movl PD_LOCKOWN(%ebx), %ecx
    call report
    popl %edx
    addl $8, %edx
    movl PD_CPROC(%ebx), %ecx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: the child ("c<n>" as parameter) reads a line from system path n,
//               the parent runs the steps described in the file header.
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
    cmpl $0, Q9X_FP_PARSIZE(%ebx)
    je parent
    movl Q9X_FP_PARAMS(%ebx), %edx
    cmpb $'t', (%edx)
    je tmode
    cmpb $'c', (%edx)
    jne parent

    // child: read a line from system path n
    movzbl 1(%edx), %ebx
    subl $'0', %ebx
    movl $Q9_IO_READLN, %eax
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_child - base), %edx
    call report
    jmp done

parent:
    call open_t1
    movl %ecx, W_PATH(%edi)
    movl %ecx, W_WPATH(%edi)
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz done

    // parameter "s": the parent writes through a second path of its own to the same device
    cmpl $0, Q9X_FP_PARSIZE(%ebx)
    je own_path_done
    movl Q9X_FP_PARAMS(%ebx), %edx
    cmpb $'s', (%edx)
    jne own_path_done
    call open_t1
    movl %ecx, W_WPATH(%edi)
    movl $(st_open2 - base), %edx
    call report
    testl %eax, %eax
    jnz close_path
own_path_done:

    // fork the child with "c<n>"
    movl W_PATH(%edi), %edx
    addl $'0', %edx
    shll $8, %edx
    orl $'c', %edx
    orl $0x0A0000, %edx                         // "c<n>\n"
    movl %edx, W_PARAM(%edi)
    subl $FORK_SIZE, %esp
    movw $Q9_SVC_FORK, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $FORK_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movw $0, Q9X_FORK_PRIORITY(%esp)
    movw $0, Q9X_FORK_PATHS(%esp)
    movl $0, Q9X_FORK_PROCID(%esp)
    leal (mod_name - base)(%esi), %edx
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
    movl Q9X_FORK_PROCID(%esp), %ecx
    addl $FORK_SIZE, %esp
    movl $(st_fork - base), %edx
    call report
    testl %eax, %eax
    jnz close_path

    // let the child start its read
    Q9X_SVC Q9_SVC_SLEEP, $SLEEP_TICKS, $0, $0, $0

    // path descriptor of the shared path
    movl W_PATH(%edi), %ecx
    movl %ecx, GETPD_PATH(%edi)
    movl $0, GETPD_PD(%edi)
    movl $Q9_IO_GETPD, %eax
    movl $GETPD_SIZE, %edx
    call iocall
    movl GETPD_PD(%edi), %edx
    movl %edx, W_PD(%edi)
    movl W_PATH(%edi), %ecx
    movl $(st_getpd - base), %edx
    call report
    testl %eax, %eax
    jz have_pd
    movl $0, W_PD(%edi)
    jmp no_look
have_pd:

    // owners while the child waits in its read
    movl $(st_pdlock - base), %edx
    call look
    movl W_PD(%edi), %ebx
    movl PD_DEV(%ebx), %ebx
    movl DEV_LOCKOWN(%ebx), %ecx
    movl $(st_dvlock - base), %edx
    call report
    movl DEV_LOCKID(%ebx), %ecx
    testl %ecx, %ecx
    jz dvlid_report
    movl LOCK_OWNER(%ecx), %ecx
dvlid_report:
    movl $(st_dvlid - base), %edx
    call report
    movl DEV_CPROC(%ebx), %ecx
    movl $(st_dvproc - base), %edx
    call report
    movl W_PD(%edi), %ebx
    movl PD_STATE(%ebx), %ecx
    movl $(st_state - base), %edx
    call report
    movl PD_CALLBACK(%ebx), %ecx
    testl %ecx, %ecx
    jz cb_report
    movl $1, %ecx
cb_report:
    movl $(st_cb - base), %edx
    call report
no_look:

    // write a line (shared path, or the own one with "s")
    movl $Q9_IO_WRITLN, %eax
    movl W_WPATH(%edi), %ebx
    leal (txt_line - base)(%esi), %ecx
    movl $TXT_LINE_LEN, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_writln - base), %edx
    call report

    // wait for the child, then look at the path while no call runs on it
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    movl $(st_wait - base), %edx
    call report
    cmpl $0, W_PD(%edi)
    je close_path
    movl $(st_idlelk - base), %edx
    call look

close_path:
    movl W_WPATH(%edi), %ebx
    cmpl W_PATH(%edi), %ebx
    je close_first
    movl %ebx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
    call report
close_first:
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

    // mode "t<n>": system-state services for the user-state process n
tmode:
    movzbl 1(%edx), %ebp
    subl $'0', %ebp
    movl %ebp, TRPN_PROC(%edi)
    movl $0, TRPN_LOCAL(%edi)
    movl $0, TRPN_SYS(%edi)
    movl $Q9_IO_TRANPN, %eax
    movl $TRPN_SIZE, %edx
    call iocall
    movl TRPN_SYS(%edi), %ecx
    movl $(st_trpn - base), %edx
    call report
    movl %ebp, TRPN_PROC(%edi)
    movl $5, TRPN_LOCAL(%edi)
    movl $0, TRPN_SYS(%edi)
    movl $Q9_IO_TRANPN, %eax
    movl $TRPN_SIZE, %edx
    call iocall
    movl TRPN_SYS(%edi), %ecx
    movl $(st_trp5 - base), %edx
    call report
    movl %ebp, GIOP_PROC(%edi)
    movl $0, GIOP_IOP(%edi)
    movl $Q9_IO_GIOPROC, %eax
    movl $GIOP_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl GIOP_IOP(%edi), %edx
    testl %edx, %edx
    jz giop_report
    cmpl $IOP_SYNC, (%edx)
    jne giop_report
    movl $1, %ecx
giop_report:
    movl $(st_giop - base), %edx
    call report
    // Q$IODel for "scf" (used by the device /t1 of process n)
    leal (scf_name - base)(%esi), %edx
    Q9X_SVC Q9_SVC_LINK, %edx, $0, $0, $0
    testl %eax, %eax
    jnz iodel_report
    pushl %ecx                                  // module header
    movl %ecx, IODEL_MODULE(%edi)
    movl $Q9_IO_IODEL, %eax
    movl $IODEL_SIZE, %edx
    call iocall
    popl %ecx
    pushl %eax
    Q9X_SVC Q9_SVC_UNLINK, %ecx, $0, $0, $0
    popl %eax
iodel_report:
    xorl %ecx, %ecx
    movl $(st_iodel - base), %edx
    call report
    // Q$IODel for this module (no I/O module)
    movl Q9X_FP_MODHEAD(%ebx), %edx
    movl %edx, IODEL_MODULE(%edi)
    movl $Q9_IO_IODEL, %eax
    movl $IODEL_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_iodelo - base), %edx
    call report

    // Q9_DevList.cur_process of /t1: as left by process n, then after own calls
    movl %ebp, TRPN_PROC(%edi)
    movl $0, TRPN_LOCAL(%edi)
    movl $Q9_IO_TRANPN, %eax
    movl $TRPN_SIZE, %edx
    call iocall
    testl %eax, %eax
    jnz done
    movl TRPN_SYS(%edi), %ecx
    movl %ecx, GETPD_PATH(%edi)
    movl $Q9_IO_GETPD, %eax
    movl $GETPD_SIZE, %edx
    call iocall
    testl %eax, %eax
    jnz done
    movl GETPD_PD(%edi), %edx
    movl PD_DEV(%edx), %edx
    movl %edx, W_DEV(%edi)
    movl $(st_dcp1 - base), %edx
    call devcproc
    leal (dev_name - base)(%esi), %edx
    movl %edx, ATT_NAME(%edi)
    movw $MODE_UPDATE, ATT_MODE(%edi)
    movl $0, ATT_DEV(%edi)
    movl $Q9_IO_ATTACH, %eax
    movl $ATT_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_tatt - base), %edx
    call report
    movl $(st_dcp2 - base), %edx
    call devcproc
    movl W_DEV(%edi), %ecx
    movl %ecx, DET_DEV(%edi)
    movl $Q9_IO_DETACH, %eax
    movl $DET_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_tdet - base), %edx
    call report
    movl $(st_dcp3 - base), %edx
    call devcproc
    call open_t1
    pushl %ecx                                  // system path number
    xorl %ecx, %ecx
    movl $(st_topen - base), %edx
    call report
    movl $(st_dcp4 - base), %edx
    call devcproc
    popl %ecx
    movl %ecx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_tclose - base), %edx
    call report
    movl $(st_dcp5 - base), %edx
    call devcproc
    jmp done

//-------------------------------------------------------------------------------------------------
// Function:     devcproc
// Description:  Report Q9_DevList.cur_process of the device in W_DEV.
// Parameter:    EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
devcproc:
    movl W_DEV(%edi), %ecx
    movl DEV_CPROC(%ecx), %ecx
    xorl %eax, %eax
    jmp report

mod_end:
