//-------------------------------------------------------------------------------------------------
// File:         q9ioman_x86_entry.S
//
// Description:  Assembler part of the x86 I/O manager (module "ioman"): module header, module
//               entry, the common entry of all I/O services, the kernel call from system state and
//               the call into a file manager entry. The C part gets the static storage of the
//               module as its first argument.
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
// 26-11-26| 0.11| Initialization call of a file manager (exec)                             | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_x86.h"

#define OG_SYSCALL   0xA8C          /* service entry for system state in the system globals */
#define MOD_TYPE     0x0C           /* system module */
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
    .long 0, 0, 0                       /* 0x18 needs, share, symbol */
    .long mod_entry - mod_start         /* 0x24 exec */
    .long 0                             /* 0x28 excpt */
    .long Q9IOX_STATE_SIZE              /* 0x2C data */
    .long 4096                          /* 0x30 stack */
    .long 0, 0, 0, 0                    /* 0x34 idata, idref, init, term */
    .long 0, 0                          /* 0x44 dbias, cbias */
    .word 0                             /* 0x4C ident */
    .long 0, 0                          /* 0x4E spare */
    .word 0                             /* 0x56 parity (set by q9x86_modfix) */
mod_name:
    .asciz "ioman"
    .balign 4

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Module entry, called once by the kernel at coldstart.
// Parameter:    EAX                              system globals
//               EBX                              static storage of the module
// Return:       EAX - 0 when the I/O manager is ready, an error number otherwise
//-------------------------------------------------------------------------------------------------
mod_entry:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl %eax                          /* arg 2: system globals */
    pushl %ebx                          /* arg 1: state */
    call q9iox_init
    addl $8, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_service_entry
// Description:  Common entry of every I/O service; the C part dispatches on the service number in
//               the parameter block.
// Parameter:    EAX                              parameter block
//               EBX                              static storage of the module
//               4(%esp)                          process descriptor of the caller
//               8(%esp)                          register frame of the caller
// Return:       EAX - error number
//-------------------------------------------------------------------------------------------------
    .globl q9iox_service_entry
    .hidden q9iox_service_entry
q9iox_service_entry:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl 12(%ebp)                      /* arg 4: register frame */
    pushl 8(%ebp)                       /* arg 3: process descriptor */
    pushl %eax                          /* arg 2: parameter block */
    pushl %ebx                          /* arg 1: state */
    call q9iox_service
    addl $16, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_kcall
// Description:  Call a kernel service from system state through the entry in the system globals.
// Parameter:    4(%esp)                          parameter block (cdecl)
// Return:       EAX - error number; other registers are preserved by the kernel entry
//-------------------------------------------------------------------------------------------------
    .globl q9iox_kcall
    .hidden q9iox_kcall
q9iox_kcall:
    pushl %ebx
    movl 8(%esp), %eax                  /* parameter block */
    movl %fs:0, %ebx                    /* system globals */
    call *OG_SYSCALL(%ebx)
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_initcall
// Description:  Call the initialization entry (exec) of a file manager once after its static
//               storage is set up: no argument, EBX = global static data, result in EAX. All
//               other registers are saved here.
// Parameter:    8(%ebp)                          entry address
//               12(%ebp)                         global static data of the file manager
// Return:       EAX - error number of the entry, 0 = ready
//-------------------------------------------------------------------------------------------------
    .globl q9iox_initcall
    .hidden q9iox_initcall
q9iox_initcall:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %ecx
    pushl %edx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    call *8(%ebp)
    leal -20(%ebp), %esp                /* whatever the entry left on the stack */
    popl %edi
    popl %esi
    popl %edx
    popl %ecx
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_fmcall
// Description:  Call a file manager entry in its convention: parameter block in EAX, second
//               argument on the stack, EBX = global static data of the file manager, result in
//               EAX. All other registers are saved here, since the convention does not say which
//               ones the entry keeps.
// Parameter:    8(%ebp)                          entry address
//               12(%ebp)                         global static data of the file manager
//               16(%ebp)                         parameter block
//               20(%ebp)                         path descriptor or device table entry
// Return:       EAX - error number of the entry
//-------------------------------------------------------------------------------------------------
    .globl q9iox_fmcall
    .hidden q9iox_fmcall
q9iox_fmcall:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    movl 16(%ebp), %eax
    pushl 20(%ebp)
    call *8(%ebp)
    leal -12(%ebp), %esp                /* whatever the entry left on the stack */
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
