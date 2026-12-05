/* USB events are polled; keep its inherited GIC route disabled. */
#include <stdint.h>
static inline void BP_DisableIRQ(unsigned int irq)
{ *(volatile uint32_t *)(uintptr_t)(0xff841180+4*(irq/32))=1U<<(irq%32); }
static inline void BP_EnableIRQ(unsigned int irq) { BP_DisableIRQ(irq); }
