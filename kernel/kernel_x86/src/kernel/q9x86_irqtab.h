/*
 * File:        q9x86_irqtab.h
 * Description: Interrupt routine lists of Q$Irq in the Q9/x86
 *              layout (system globals +0xB18) and their dispatch.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 */

#ifndef Q9X86_IRQTAB_H
#define Q9X86_IRQTAB_H

#include <stdint.h>

#include "q9x86_cpu.h"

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
