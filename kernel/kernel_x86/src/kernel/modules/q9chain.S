//-------------------------------------------------------------------------------------------------
// File:         q9chain.S
//
// Description:  Test module "q9chain" (user state) for Q$Chain, Q$Chainm and Q$Mem. Started
//               without parameters it chains to "nosuchmod" (must fail with QErr$MNF and return),
//               checks Q$Mem, refuses a Q$Chainm to an address without a module, and then chains
//               to itself by its module address with the parameter "x". Started with parameters it
//               reports and ends with the first parameter byte as exit status, so the parent sees
//               0x78 from the same process ID it forked.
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

#define CHAIN_SIZE   34         /* Q$Chain block */
#define CHAIN_AREA   40

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 1024

mod_name:
    .asciz "q9chain"
name_missing:
    .asciz "nosuchmod"
param_x:
    .ascii "x"
msg_chained:
    .ascii "q9chain: chained\n"
    .equ MSG_CHAINED_LEN, . - msg_chained
msg_error:
    .ascii "q9chain: ERROR\n"
    .equ MSG_ERROR_LEN, . - msg_error

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     chain
// Description:  Q$Chain with inherited priority and no paths given.
// Parameter:    EDX                              module name
//               EDI                              parameters
//               EBP                              parameter size
// Return:       EAX - error code (only when the chain failed); ECX destroyed
//-------------------------------------------------------------------------------------------------
chain:
    movw $Q9_SVC_CHAIN, %ax
//-------------------------------------------------------------------------------------------------
// Function:     chain_code
// Description:  Same as chain with the function code in AX (Q$Chain or Q$Chainm).
//               Q$Chainm EDX is the module header).
// Parameter:    void                             no parameter
// Return:       EAX = error code (only on an error)
//-------------------------------------------------------------------------------------------------
chain_code:
    subl $CHAIN_AREA, %esp
    movw %ax, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $CHAIN_SIZE, Q9X_PB_PARAMSIZE(%esp)
    movl $0, Q9X_CHAIN_PRIORITY(%esp)   /* priority and path count */
    movl %edx, Q9X_CHAIN_NAME(%esp)
    movl %edi, Q9X_CHAIN_PARAMS(%esp)
    movl $0, Q9X_CHAIN_MEMSIZE(%esp)
    movl %ebp, Q9X_CHAIN_PARSIZE(%esp)
    movw $0, Q9X_CHAIN_TYLAN(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    addl $CHAIN_AREA, %esp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (position independent, ESI = run address of "base").
// Parameter:    EAX                              fork parameter record
// Return:       Never; ends with Q$Exit (first parameter byte, or 1 on an error).
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl %eax, %ebx                     /* fork parameter record */
    call base
base:
    popl %esi
    cmpl $0, Q9X_FP_PARSIZE(%ebx)
    jne chained

    leal (name_missing - base)(%esi), %edx
    xorl %edi, %edi
    xorl %ebp, %ebp
    call chain
    cmpl $0xDD, %eax                    /* QErr$MNF, and we still run */
    jne failed
    /* Q$Mem: size 0 reports the data area (end = start + size); a larger
     * size is refused (0xED), one that would cut off our stack too (0xDF). */
    Q9X_SVC Q9_SVC_MEM, $0, $0, $0, $0
    testl %eax, %eax
    jnz failed
    testl %ecx, %ecx                    /* size */
    jz failed
    movl %ecx, %edi
    cmpl %esp, %edx                     /* end lies above our stack */
    jbe failed
    leal 0x1000(%edi), %ecx
    Q9X_SVC Q9_SVC_MEM, $0, %ecx, $0, $0
    cmpl $0xED, %eax
    jne failed
    Q9X_SVC Q9_SVC_MEM, $0, $16, $0, $0
    cmpl $0xDF, %eax
    jne failed

    /* Q$Chainm: an address without a module is refused (QErr$MNF); then
     * chain to ourselves through our own module address. */
    movl $4, %edx
    xorl %edi, %edi
    xorl %ebp, %ebp
    movw $Q9_SVC_CHAINM, %ax
    call chain_code
    cmpl $0xDD, %eax
    jne failed
    leal (mod_start - base)(%esi), %edx
    leal (param_x - base)(%esi), %edi
    movl $1, %ebp
    movw $Q9_SVC_CHAINM, %ax
    call chain_code                     /* returns only on an error */
failed:
    Q9X_PRINT msg_error, MSG_ERROR_LEN
    Q9X_EXIT $1

chained:
    Q9X_PRINT msg_chained, MSG_CHAINED_LEN
    movl Q9X_FP_PARAMS(%ebx), %edx
    movzbl (%edx), %eax
    Q9X_EXIT %eax

mod_end:
