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

/*
 * Q9X_MODHDR
 * Emit the 88-byte Q9 module header at mod_start. The module must
 * define the labels mod_name, mod_entry and mod_end. Size and header
 * parity are fixed up after linking by q9x86_modfix.
 *
 * Parameters:
 *   type, lang - module type and language
 *   attr, rev  - attributes and revision
 *   edition    - edition number
 *   data       - static data size in bytes
 *   stack      - stack size in bytes
 *   excpt      - optional: offset of the "uninitialised trap" entry
 *   init, term - optional: offsets of the init and term routines of a
 *                trap handler
 */
.macro Q9X_MODHDR type, lang, attr, rev, edition, data, stack, excpt=0, init=0, term=0
    .text
    .global mod_start, mod_entry
mod_start:
#ifndef Q9X_MODULE_SYNC
#define Q9X_MODULE_SYNC 0x4AFC
#endif
    .short Q9X_MODULE_SYNC                        /* 0x00 header field sync */
    .short 0x0002                        /* 0x02 header field sysrev */
    .long mod_end - mod_start           /* 0x04 header field size */
    .long 0                             /* 0x08 header field owner */
    .long mod_name - mod_start          /* 0x0C header field name */
    .short 0x0555                        /* 0x10 header field access */
    .short (\type << 8) | \lang          /* 0x12 header field tylan */
    .short (\attr << 8) | \rev           /* 0x14 header field attrev */
    .short \edition                      /* 0x16 header field edit */
    .long 0, 0, 0                       /* 0x18 needs, share, symbol */
    .long mod_entry - mod_start         /* 0x24 header field exec */
    .long \excpt                        /* 0x28 header field excpt */
    .long \data                         /* 0x2C header field data */
    .long \stack                        /* 0x30 header field stack */
    .long 0, 0                          /* 0x34 header field idata, header field idref */
    .long \init                         /* 0x3C header field init */
    .long \term                         /* 0x40 header field term */
    .fill 18, 1, 0                      /* 0x44 data bias, reserved */
    .short 0                             /* 0x56 header parity */
.endm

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
