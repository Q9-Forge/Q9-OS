//-------------------------------------------------------------------------------------------------
// File:         q9x86_sel.h
//
// Description:  Segment selectors of the kernel's GDT. Plain #defines only: included from C and
//               from assembler sources.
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

#ifndef Q9X86_SEL_H
#define Q9X86_SEL_H

/*
 * The selector values match the Q9 interface: in system state FS
 * holds 0x08, a small segment whose first word is the address of the
 * system globals (system modules read FS:[0]). The four code/data
 * selectors are the ones put into the register image of a new process.
 * The position of the TSS is our own choice.
 */
#define Q9X_SEL_SYSGLOB 0x08    /* GDT index 1: system-globals pointer cell */
#define Q9X_SEL_TSS     0x18    /* GDT index 3: task state segment */
#define Q9X_SEL_KCODE   0x20    /* GDT index 4: system-state code */
#define Q9X_SEL_UCODE   0x2B    /* GDT index 5: user-state code, RPL 3 */
#define Q9X_SEL_UDATA   0x33    /* GDT index 6: user-state data, RPL 3 */
#define Q9X_SEL_KDATA   0x38    /* GDT index 7: system-state data */

#endif /* Q9X86_SEL_H */
