//-------------------------------------------------------------------------------------------------
// File:         q9x86_isr.S
//
// Description:  Interrupt entry: 256 fixed-size vector stubs, the common register save/restore
//               path and the process exit stub.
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

#include "q9x86_sel.h"
#include "q9x86_svcnum.h"
#include "q9x86_frame.h"

/*
 * Vector stubs. Every stub is padded to 16 bytes so that the IDT can be
 * filled by address arithmetic (stub n = Q9X_IsrStubs + 16 * n).
 * The register frame has no error code slot (Q9 layout): STUB_E,
 * for the exceptions where the CPU pushes one, moves it to
 * Q9X_TrapErrorCode before pushing the vector number.
 */
#define STUB_N(n) .balign 16 ; pushl $(n) ; jmp Q9X_IsrCommon ;
#define STUB_E(n) .balign 16 ; popl %ss:Q9X_TrapErrorCode ; pushl $(n) ; jmp Q9X_IsrCommon ;
#define ROW16(b) \
    STUB_N(b+0)  STUB_N(b+1)  STUB_N(b+2)  STUB_N(b+3)  \
    STUB_N(b+4)  STUB_N(b+5)  STUB_N(b+6)  STUB_N(b+7)  \
    STUB_N(b+8)  STUB_N(b+9)  STUB_N(b+10) STUB_N(b+11) \
    STUB_N(b+12) STUB_N(b+13) STUB_N(b+14) STUB_N(b+15)

    .text
//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IsrStubs
// Description:  Table of 256 entry stubs, one per interrupt vector, 16 bytes each (see above);
//               the IDT points to them. Each pushes its vector number and goes to Q9X_IsrCommon.
// Parameter:    stack                            EIP, CS, EFLAGS [, ESP, SS] from the CPU
// Return:       Via Q9X_IsrCommon.
//-------------------------------------------------------------------------------------------------
    .balign 16
    .globl Q9X_IsrStubs
Q9X_IsrStubs:
    /* 0x00-0x1F: CPU exceptions (error code: 8, 10-14, 17, 21, 29, 30) */
    STUB_N(0)  STUB_N(1)  STUB_N(2)  STUB_N(3)
    STUB_N(4)  STUB_N(5)  STUB_N(6)  STUB_N(7)
    STUB_E(8)  STUB_N(9)  STUB_E(10) STUB_E(11)
    STUB_E(12) STUB_E(13) STUB_E(14) STUB_N(15)
    STUB_N(16) STUB_E(17) STUB_N(18) STUB_N(19)
    STUB_N(20) STUB_E(21) STUB_N(22) STUB_N(23)
    STUB_N(24) STUB_N(25) STUB_N(26) STUB_N(27)
    STUB_N(28) STUB_E(29) STUB_E(30) STUB_N(31)
    /* 0x20-0xFF: hardware interrupts and software interrupts */
    ROW16(0x20) ROW16(0x30) ROW16(0x40) ROW16(0x50)
    ROW16(0x60) ROW16(0x70) ROW16(0x80) ROW16(0x90)
    ROW16(0xA0) ROW16(0xB0) ROW16(0xC0) ROW16(0xD0)
    ROW16(0xE0) ROW16(0xF0)

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IsrCommon
// Description:  Save the interrupted context as a Q9X_TrapFrame, call the C
//               dispatcher and resume the frame it returns. Returning a different
//               frame is how the kernel switches processes.
// Parameter:    stack                            vector number, EIP, CS, EFLAGS [, ESP, SS]
// Return:       Via IRET into the selected context.
//-------------------------------------------------------------------------------------------------
    .balign 16
Q9X_IsrCommon:
    pushal
    pushw %gs                           /* 16-bit pushes: 8 bytes in all */
    pushw %fs
    pushw %es
    pushw %ds
    movw $Q9X_SEL_KDATA, %ax            /* system data segments */
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %gs
    movw $Q9X_SEL_SYSGLOB, %ax          /* FS:[0] = system globals */
    movw %ax, %fs
    movl %cr0, %eax
    movl %eax, Q9X_TF_CR0(%esp)         /* CR0 slot of the frame */
    cld
    movl %esp, %eax
    pushl %eax                          /* arg: pointer to the frame */
    call Q9X_IsrDispatch
    movl %eax, %esp                     /* frame (and stack) to resume */
    popw %ds
    popw %es
    popw %fs
    popw %gs
    popal
    addl $4, %esp                       /* drop the vector number */
    iret

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskExitStub
// Description:  Return address planted below every new process: when the entry
//               function returns, its result in EAX becomes the Q$Exit status.
// Parameter:    EAX                              exit status
// Return:       Never.
//-------------------------------------------------------------------------------------------------
    .globl Q9X_TaskExitStub
Q9X_TaskExitStub:
    subl $16, %esp                      /* Q$Exit block: header + status */
    movw $Q9_SVC_EXIT, Q9X_PB_CODE(%esp)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $16, Q9X_PB_PARAMSIZE(%esp)    /* size of the whole block */
    movl %eax, Q9X_EXIT_STATUS(%esp)
    movl %esp, %eax                     /* block in EAX (and ECX) */
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
exit_hang:                              /* not reached */
    jmp exit_hang
