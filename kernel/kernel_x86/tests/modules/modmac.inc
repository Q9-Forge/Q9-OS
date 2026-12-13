//-------------------------------------------------------------------------------------------------
// File:         modmac.inc
//
// Description:  Assembler macros for hand-written Q9/x86 test modules: module header, system call,
//               console output.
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

#include "../../../kernel_common/module_header.inc"

/*
 * Q9X_SVCE
 * Issue one system call with a parameter block built on the stack and
 * an explicit block edition. The block has the common header and room
 * for seven parameter words; the first four are given, the rest is 0.
 * The arguments must not be ESP-relative operands.
 *
 * Parameters:
 *   func           - function code (Q9_SVC_*)
 *   edition        - block edition
 *   p0, p1, p2, p3 - parameter words at block offsets 12, 16, 20, 24
 * Returns:
 *   EAX - error code; EDX - parameter word 0; ECX - parameter word 1.
 *   (Results are fetched before the block is released: memory below
 *   ESP may be overwritten by an interrupt at any time.)
 */
.macro Q9X_SVCE func, edition, p0, p1, p2, p3
    subl $Q9X_PB_MAXSIZE, %esp
    movl \p0, Q9X_PB_P0(%esp)
    movl \p1, Q9X_PB_P1(%esp)
    movl \p2, Q9X_PB_P2(%esp)
    movl \p3, Q9X_PB_P3(%esp)
    movl $0, 28(%esp)
    movl $0, 32(%esp)
    movl $0, 36(%esp)
    movw $\func, Q9X_PB_CODE(%esp)
    movw $\edition, Q9X_PB_EDITION(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $Q9X_PB_MAXSIZE, Q9X_PB_PARAMSIZE(%esp)    /* whole block */
    movl %esp, %eax                     /* block in EAX */
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    movl Q9X_PB_P0(%esp), %edx
    movl Q9X_PB_P1(%esp), %ecx
    addl $Q9X_PB_MAXSIZE, %esp
.endm

/*
 * Q9X_SVC
 * System call with the standard block edition; see Q9X_SVCE.
 */
.macro Q9X_SVC func, p0, p1, p2, p3
    Q9X_SVCE \func, Q9X_SVC_EDITION, \p0, \p1, \p2, \p3
.endm

/*
 * Q9X_EXIT
 * End the process with Q$Exit. A module process has no return address
 * on its stack, so it must never execute RET from its entry level.
 *
 * Parameters:
 *   status - exit status (immediate or register)
 * Returns:
 *   Never.
 */
.macro Q9X_EXIT status
    Q9X_SVC Q9_SVC_EXIT, \status, $0, $0, $0
    ud2                                 /* not reached */
.endm

/*
 * Q9X_PRINT
 * Write a text to the kernel console. Requires the module convention
 * that ESI holds the run address of the label "base".
 *
 * Parameters:
 *   label  - start of the text
 *   length - number of characters (absolute symbol)
 * Returns:
 *   EAX - error code; ECX and EDX are destroyed.
 */
.macro Q9X_PRINT label, length
    leal (\label - base)(%esi), %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %edx, $\length, $0, $0
.endm
