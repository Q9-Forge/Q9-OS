//-------------------------------------------------------------------------------------------------
// File:         q9sc16550_x86_entry.S
//
// Description:  Assembler part of the x86 16550 UART SCF driver (module "sc16550"): Q9 module
//               header, position-independent initialization of Q9_ScfDrvDispatch + ISR runtime
//               address, IRQ entry stub (EAX/EBX = statics), and system-state kernel call helper.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9sc16550_x86.h"

#define OG_SYSCALL   0xA8C          /* service entry for system state in the system globals */
#define MOD_TYPE     0x0E           /* device driver (Q9_MT_DEVDRVR) */
#define MOD_LANG     0x01           /* machine code */
#define MOD_ATTR     0xA0           /* re-entrant, system state */
#define MOD_EDITION  1

    .section .text.q9head, "ax"
    .globl mod_start
    .hidden mod_start
mod_start:
    .word 0x4AFC                        /* 0x00 sync */
    .word 0x0002                        /* 0x02 sysrev */
    .long 0                             /* 0x04 size (set by q9x86_modfix) */
    .long 0                             /* 0x08 owner */
    .long mod_name - mod_start          /* 0x0C name */
    .word 0x0555                        /* 0x10 access */
    .word (MOD_TYPE << 8) | MOD_LANG    /* 0x12 type/language */
    .word (MOD_ATTR << 8) | 0           /* 0x14 attributes/revision */
    .word MOD_EDITION                   /* 0x16 edition */
    .long 0, 0, 0                       /* 0x18 needs, share (=0), symbol */
    .long mod_entry - mod_start         /* 0x24 exec */
    .long 0                             /* 0x28 excpt */
    .long Q9U16550_STATE_SIZE           /* 0x2C data */
    .long 1024                          /* 0x30 stack */
    .long 0, 0, 0, 0                    /* 0x34 idata, idref, init, term */
    .long 0, 0                          /* 0x44 dbias, cbias */
    .word 0                             /* 0x4C ident */
    .long 0, 0                          /* 0x4E spare */
    .word 0                             /* 0x56 parity (set by q9x86_modfix) */
mod_name:
    .asciz "sc16550"
    .balign 4

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Populate Q9_ScfDrvDispatch (offsets 0..20) and isr_entry (offset 24) at EBX
//               using PC-relative runtime addresses.
// Parameter:    EBX                              Q9U16550_State *
// Return:       EAX - 0
//-------------------------------------------------------------------------------------------------
mod_entry:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    call 1f
1:
    popl %edx
    subl $(1b - mod_start), %edx
    movl $0x51395344, (%ebx)            /* Q9_SCFDRV_MAGIC */
    leal (fn_offsets - mod_start)(%edx), %esi
    leal 4(%ebx), %edi
    movl $6, %ecx                       /* 5 dispatch entries + isr_entry */
2:
    movl (%esi), %eax
    addl %edx, %eax
    movl %eax, (%edi)
    addl $4, %esi
    addl $4, %edi
    decl %ecx
    jnz 2b
    xorl %eax, %eax
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_isr_stub
// Description:  Hardware IRQ entry invoked by kernel Q9X_NativeIrq with EAX = EBX = statics.
// Parameter:    EAX, EBX                         Q9U16550_State *
// Return:       EAX - 0 (claimed) or Q9_ERR_NOTME (0xB0)
//-------------------------------------------------------------------------------------------------
q9u16550_isr_stub:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl %ebx                          /* arg 1: Q9U16550_State * */
    call q9u16550_isr
    addl $4, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_kcall
// Description:  Issue a kernel service call from system state via system globals OG_SYSCALL.
// Parameter:    4(%esp)                          parameter block (cdecl)
// Return:       EAX - error number
//-------------------------------------------------------------------------------------------------
    .globl q9u16550_kcall
    .hidden q9u16550_kcall
q9u16550_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *OG_SYSCALL(%ebx)
    popl %ebx
    ret

    .balign 4
fn_offsets:
    .long q9u16550_init     - mod_start
    .long q9u16550_term     - mod_start
    .long q9u16550_read     - mod_start
    .long q9u16550_write    - mod_start
    .long q9u16550_ready    - mod_start
    .long q9u16550_isr_stub - mod_start
