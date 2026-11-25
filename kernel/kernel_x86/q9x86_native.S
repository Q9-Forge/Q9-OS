//-------------------------------------------------------------------------------------------------
// File:         q9x86_native.S
//
// Description:  Calls between the C kernel and code that follows the Q9/x86 register conventions:
//               service routines of system modules, module entry points and the service entry that
//               system modules call through the system globals.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Register frame offsets by name (q9x86_frame.h)                           | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_frame.h"

#define ERR_UNKSVC 0xD0              /* Q9_ERR_UNKSVC (the C header uses U suffixes) */

    .text

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_NativeService
// Description:  Call a service routine registered by a system module. The routine
//               gets EAX = parameter block, EBX = its data pointer and, on the stack,
//               the process descriptor and the caller's register frame. It may
//               destroy every register except ESP and EBP.
//               Called from C (cdecl).
// Parameter:    8(%ebp)                          routine address
//               12(%ebp)                         data pointer for EBX
//               16(%ebp)                         parameter block
//               20(%ebp)                         process descriptor
//               24(%ebp)                         register frame of the caller
// Return:       EAX                              error code of the routine
//-------------------------------------------------------------------------------------------------
    .globl Q9X_NativeService
Q9X_NativeService:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    movl 16(%ebp), %eax
    pushl 24(%ebp)
    pushl 20(%ebp)
    call *8(%ebp)
    addl $8, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_NativeModuleEntry
// Description:  Call the entry point of a system module: EAX = system globals, EBX =
//               the module's static storage, which is also passed on the stack.
//               Called from C (cdecl).
// Parameter:    8(%ebp)                          entry address
//               12(%ebp)                         static storage of the module
//               16(%ebp)                         system globals
// Return:       EAX                              error code of the module (0 = started)
//-------------------------------------------------------------------------------------------------
    .globl Q9X_NativeModuleEntry
Q9X_NativeModuleEntry:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    movl 16(%ebp), %eax
    pushl %ebx
    call *8(%ebp)
    addl $4, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_NativeIrq
// Description:  Call an interrupt routine installed with Q$Irq, in the convention of
//               the Q9 interrupt dispatch: EAX = value given, EBX = the routine's
//               statics, on the stack the register frame and the vector number. The
//               routine may destroy every register except ESP and EBP.
//               Called from C (cdecl).
// Parameter:    8(%ebp)                          routine address
//               12(%ebp)                         statics for EBX
//               16(%ebp)                         value for EAX
//               20(%ebp)                         register frame
//               24(%ebp)                         vector number
// Return:       EAX                              result of the routine
//                                                (0xB0 = interrupt not handled)
//-------------------------------------------------------------------------------------------------
    .globl Q9X_NativeIrq
Q9X_NativeIrq:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    movl 16(%ebp), %eax
    pushl 24(%ebp)
    pushl 20(%ebp)
    cld
    call *8(%ebp)
    addl $8, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_NativeTrap
// Description:  Call a trap handler (linked with Q$Tlink) for a trap call, the way the
//               Q9 dispatcher does: the handler runs in system state with the
//               caller's EDI, ESI, EBP, EDX, ECX and EAX and with EBX = its own
//               statics. On its stack it finds the caller's EBX, then the trap/function
//               word pair, then the return address; it removes the two values itself
//               before it returns. Its EAX becomes the caller's EAX.
//               Called from C (cdecl).
// Parameter:    8(%ebp)                          handler entry
//               12(%ebp)                         statics for EBX
//               16(%ebp)                         register frame of the caller
//               20(%ebp)                         trap number (low word) and
//                                                function number (high word)
// Return:       Nothing (the result is stored in the frame).
//-------------------------------------------------------------------------------------------------
    .globl Q9X_NativeTrap
Q9X_NativeTrap:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl %ebp                          /* survives a handler changing EBP */
    movl 16(%ebp), %eax
    pushl %eax                          /* frame, popped after the return */
    call 1f
1:  addl $(2f - 1b), (%esp)             /* return address of the handler */
    pushl 20(%ebp)
    pushl Q9X_TF_EBX(%eax)               /* caller's EBX */
    pushl 8(%ebp)
    movl 12(%ebp), %ebx
    movl Q9X_TF_EDI(%eax), %edi
    movl Q9X_TF_ESI(%eax), %esi
    movl Q9X_TF_EDX(%eax), %edx
    movl Q9X_TF_ECX(%eax), %ecx
    movl Q9X_TF_EBP(%eax), %ebp
    movl Q9X_TF_EAX(%eax), %eax
    cld
    ret                                 /* enter the handler */
2:  popl %esi                           /* frame */
    movl %eax, Q9X_TF_EAX(%esi)
    popl %ebp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_NativeTrapSetup
// Description:  Call the initialisation or termination routine of a trap handler
//               module: EAX = trap number, EBX = the handler's statics, two values on
//               the stack.
//               Called from C (cdecl).
// Parameter:    8(%ebp)                          routine address
//               12(%ebp)                         statics for EBX
//               16(%ebp)                         trap number for EAX
//               20(%ebp)                         first stack value
//               24(%ebp)                         second stack value
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
    .globl Q9X_NativeTrapSetup
Q9X_NativeTrapSetup:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    movl 16(%ebp), %eax
    pushl 24(%ebp)
    pushl 20(%ebp)
    cld
    call *8(%ebp)
    leal -12(%ebp), %esp                /* whatever the routine left */
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SysCallEntry
// Description:  Service entry for callers in system state. Its address is published
//               in the system globals; a system module loads the globals pointer from
//               FS:[0] into EBX and calls it. Interrupts are held off for the call,
//               like on the INT 0xFF path.
// Parameter:    EAX                              parameter block
//               EBX                              system globals (not used)
// Return:       EAX                              error code; all other registers are preserved.
//-------------------------------------------------------------------------------------------------
    .globl Q9X_SysCallEntry
Q9X_SysCallEntry:
    pushfl
    cli
    pushl %ecx
    pushl %edx
    pushl %eax                          /* arg: parameter block */
    call Q9X_SvcFromSystem
    addl $4, %esp
    popl %edx
    popl %ecx
    popfl
    ret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_HookNop / Q9X_HookUnknown
// Description:  Default targets of the hook pointers in the system globals.
// Parameter:    none
// Return:       EAX - 0 (no operation) or Q9_ERR_UNKSVC (service not available)
//-------------------------------------------------------------------------------------------------
    .globl Q9X_HookNop
Q9X_HookNop:
    xorl %eax, %eax
    ret

    .globl Q9X_HookUnknown
Q9X_HookUnknown:
    movl $ERR_UNKSVC, %eax
    ret
