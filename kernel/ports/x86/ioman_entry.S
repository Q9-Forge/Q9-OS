//-------------------------------------------------------------------------------------------------
// File:         ioman_entry.S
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

#include "q9ioman.h"

#include "q9k_osglob.h"
#include "module_header.inc"
    Q9X_MODHDR 0x0c, 1, 0xa0, 0, 1, Q9IOX_STATE_SIZE, 4096, flat=1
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
    call *Q9X_OG_SYSCALL(%ebx)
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
