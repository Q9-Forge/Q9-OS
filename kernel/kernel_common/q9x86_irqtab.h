//-------------------------------------------------------------------------------------------------
// File:         q9x86_irqtab.h
//
// Description:  Interrupt routine lists of Q$Irq in the Q9/x86 layout (system globals,
//               Q9X_OG_IRQ_TABLE) and their dispatch.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_IRQTAB_H
#define Q9X86_IRQTAB_H

#include <stdint.h>

#include "q9x86_port.h"

/* Results of Q9X_IrqPoll. */
#define Q9X_IRQ_NONE      0     /* no routine installed for the vector */
#define Q9X_IRQ_HANDLED   1     /* a routine took the interrupt */
#define Q9X_IRQ_UNCLAIMED 2     /* every routine answered QErr$NotMe */

/* Create the end node and point every vector's list at it. */
uint32_t Q9X_IrqTableInit(void);

/* Q$Irq service (system state): install or remove a routine. */
uint32_t Q9X_IrqService(uint8_t *block, void *context);

/* Call the routines of a vector in priority order until one claims it. */
int Q9X_IrqPoll(Q9X_TrapFrame *frame, uint32_t vector);

#endif /* Q9X86_IRQTAB_H */
