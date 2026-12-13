//-------------------------------------------------------------------------------------------------
// File:         q9iodl.S
//
// Description:  Test module "q9iodl" (user state) for two attaches of one device at the same time.
//               The parent forks itself as a child ("c") and then attaches "/h0" (IDE disk, rbf
//               with rb1003; the first attach reads the disk and sleeps for its interrupt); the
//               child attaches "/h0" as well, opens its root directory, closes it again and ends
//               with the device table entry as its exit status. The parent reports its attach,
//               whether both got the same device table entry, opens the root itself, then both
//               detach steps. With the parameter "s" the device is "/ip0" instead (SPF: its attach
//               starts the receiver process spf_rx and sleeps until it is ready; nothing is
//               opened; "mbinstall -m=2048K" runs first). Every step is reported on the kernel console ("q9iodl: <step> <error>
//               <value>"); the exit status is the number of steps reached. Modules: picsub rbf
//               rb1003 h0 with Q9X_DISK, or for "s": sysmbuf mbinstall spf spf_rx spip ip0.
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
#define Q9_IO_ATTACH     150
#define Q9_IO_CLOSE      152
#define Q9_IO_DETACH     155
#define Q9_IO_OPEN       159
#define ATT_NAME     12         /* attach, open: u32 name */
#define ATT_MODE     16         /* u16 access mode */
#define ATT_DEV      18         /* attach: out u32 device table entry */
#define ATT_SIZE     22
#define OPEN_PATH    18         /* open: out u32 path number */
#define OPEN_SIZE    22
#define DET_DEV      12         /* detach: u32 device table entry */
#define DET_SIZE     16
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define FORK_SIZE    40         /* Q$Fork block */
#define MODE_READ    1          /* access mode: read */
#define MODE_DIR     0x81       /* read a directory */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_DEV        40         /* device table entry from Q$Attach */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_PARAM      48         /* parameter for the child */
#define W_CHILDDEV   52         /* device table entry of the child */
#define W_NAME       56         /* device to attach */
#define W_MSG        64         /* report line, 32 bytes */
#define W_SIZE       96

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iodl"
n_h0:
    .asciz "/h0"
n_root:
    .asciz "/h0"
n_ip0:
    .asciz "/ip0"
n_mbinst:
    .asciz "mbinstall"
p_mbinst:
    .ascii "-m=2048K\n"
    .equ P_MBINST_LEN, . - p_mbinst
txt_prefix:
    .ascii "q9iodl: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_fork:   .ascii "fork    "
st_mbin:   .ascii "mbinstal"
st_att:    .ascii "attach  "
st_open:   .ascii "open    "
st_wait:   .ascii "wait    "
st_same:   .ascii "same-dev"
st_det:    .ascii "detach  "
st_cdet:   .ascii "c-detach"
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
// Description:  Print "q9iodl: <step> <error> <value>" and count the step.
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
// Function:     attach
// Description:  Q$Attach of the device in W_NAME for reading; the entry is kept in W_DEV.
// Parameter:    -
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
attach:
    movl W_NAME(%edi), %edx
    movl %edx, ATT_NAME(%edi)
    movw $MODE_READ, ATT_MODE(%edi)
    movl $0, ATT_DEV(%edi)
    movl $Q9_IO_ATTACH, %eax
    movl $ATT_SIZE, %edx
    call iocall
    movl ATT_DEV(%edi), %edx
    movl %edx, W_DEV(%edi)
    ret

//-------------------------------------------------------------------------------------------------
// Function:     open_root
// Description:  Open the root directory of /h0 and close it again.
// Parameter:    -
// Return:       EAX - error code of the open
//-------------------------------------------------------------------------------------------------
open_root:
    leal (n_root - base)(%esi), %edx
    movl %edx, ATT_NAME(%edi)
    movw $MODE_DIR, ATT_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl $Q9_IO_OPEN, %eax
    movl $OPEN_SIZE, %edx
    call iocall
    testl %eax, %eax
    jnz 1f
    pushl %eax
    movl OPEN_PATH(%edi), %edx
    movl %edx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    popl %eax
1:
    ret

//-------------------------------------------------------------------------------------------------
// Function:     detach
// Description:  Q$Detach of a device table entry.
// Parameter:    EBX                              device table entry
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
detach:
    movl %ebx, DET_DEV(%edi)
    movl $Q9_IO_DETACH, %eax
    movl $DET_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: the child ("c") attaches, opens the root, detaches and ends with its
//               device table entry; the parent runs the steps described in the file header.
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
    leal (n_h0 - base)(%esi), %edx
    movl %edx, W_NAME(%edi)
    movl $0x0A63, W_PARAM(%edi)                 // "c\n" for the child
    cmpl $0, Q9X_FP_PARSIZE(%ebx)
    je parent
    movl Q9X_FP_PARAMS(%ebx), %edx
    cmpb $'s', (%edx)
    je spf
    cmpb $'c', (%edx)
    jne parent
    cmpb $'s', 1(%edx)
    jne child
    leal (n_ip0 - base)(%esi), %edx
    movl %edx, W_NAME(%edi)

    // child: attach, open the root (/h0 only), detach; the entry is the exit status
child:
    call attach
    testl %eax, %eax
    jnz child_fail
    leal (n_ip0 - base)(%esi), %edx
    cmpl %edx, W_NAME(%edi)
    je 1f
    call open_root
1:
    movl W_DEV(%edi), %ebx
    Q9X_EXIT %ebx
child_fail:
    movl $1, %ebx
    Q9X_EXIT %ebx

spf:
    leal (n_ip0 - base)(%esi), %edx
    movl %edx, W_NAME(%edi)
    movl $0x0A7363, W_PARAM(%edi)               // "cs\n" for the child
    // the mbuf pool SPF needs: run "mbinstall -m=2048K" and wait for it
    subl $FORK_SIZE, %esp
    movw $Q9_SVC_FORK, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $FORK_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movw $0, Q9X_FORK_PRIORITY(%esp)
    movw $0, Q9X_FORK_PATHS(%esp)
    movl $0, Q9X_FORK_PROCID(%esp)
    leal (n_mbinst - base)(%esi), %edx
    movl %edx, Q9X_FORK_NAME(%esp)
    leal (p_mbinst - base)(%esi), %edx
    movl %edx, Q9X_FORK_PARAMS(%esp)
    movl $0, Q9X_FORK_MEMSIZE(%esp)
    movl $P_MBINST_LEN, Q9X_FORK_PARSIZE(%esp)
    movl $0, Q9X_FORK_TYLAN(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    addl $FORK_SIZE, %esp
    testl %eax, %eax
    jnz 1f
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
1:
    movl $(st_mbin - base), %edx
    call report
parent:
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
    addl $FORK_SIZE, %esp
    xorl %ecx, %ecx
    movl $(st_fork - base), %edx
    call report
    testl %eax, %eax
    jnz done

    // the parent attaches at the same time
    call attach
    xorl %ecx, %ecx
    movl $(st_att - base), %edx
    call report
    testl %eax, %eax
    jnz done
    leal (n_ip0 - base)(%esi), %edx
    cmpl %edx, W_NAME(%edi)
    je 1f
    call open_root
    xorl %ecx, %ecx
    movl $(st_open - base), %edx
    call report
1:

    // the child's entry must be the same device
    Q9X_SVC Q9_SVC_WAIT, $0, $0, $0, $0
    movl %ecx, W_CHILDDEV(%edi)
    xorl %ecx, %ecx
    movl $(st_wait - base), %edx
    call report
    xorl %ecx, %ecx
    movl W_CHILDDEV(%edi), %edx
    cmpl W_DEV(%edi), %edx
    jne 1f
    movl $1, %ecx
1:
    xorl %eax, %eax
    movl $(st_same - base), %edx
    call report

    // detach both users (the child's entry, then the own one)
    movl W_CHILDDEV(%edi), %ebx
    call detach
    xorl %ecx, %ecx
    movl $(st_cdet - base), %edx
    call report
    movl W_DEV(%edi), %ebx
    call detach
    xorl %ecx, %ecx
    movl $(st_det - base), %edx
    call report
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
