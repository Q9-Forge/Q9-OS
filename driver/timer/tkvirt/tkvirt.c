/* tkvirt: QEMU virt GICv2 + nonsecure physical ARM timer, EL1 system module. */
#include "system.h"
#include "platform.h"
#include <stdint.h>
#define GICD ((uintptr_t)Q9A_GICD_BASE)
#define GICC ((uintptr_t)Q9A_GICC_BASE)
#define TIMER_IRQ 30U
#define REG32(base, offset) (*(volatile uint32_t *)((base) + (offset)))

static uint32_t acknowledge(void)
{
    return REG32(GICC, 0x0c); /* GICC_IAR: preserve the complete token for EOI. */
}
static void complete(uint32_t token)
{
    __asm__ volatile("dsb sy" : : : "memory");
    REG32(GICC, 0x10) = token;
    __asm__ volatile("dsb sy" : : : "memory");
}
static void arm(uint64_t deadline)
{
    uint64_t enabled = 1;
    __asm__ volatile("msr cntp_cval_el0, %0; msr cntp_ctl_el0, %1; isb"
                     : : "r"(deadline), "r"(enabled) : "memory");
}
static void stop(void)
{
    __asm__ volatile("msr cntp_ctl_el0, xzr; isb" : : : "memory");
}
int q9a_ticker_start(uint32_t hz, struct q9a_ticker_ops *ops)
{
    uint64_t frequency;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    if (!ops || !hz || hz > frequency) return -1;
    stop();
    /* This bring-up module owns the single-CPU interrupt controller setup.
       Only the timer PPI is enabled; UART input is polled by the scheduler. */
    REG32(GICD, 0) = 0;
    REG32(GICC, 0) = 0;
#ifdef Q9A_BOARD_PI400
    unsigned int banks=(REG32(GICD,4)&31U)+1;
    for(unsigned int i=0;i<banks;i++) {
        REG32(GICD,0x180+4*i)=0xffffffff;
        REG32(GICD,0x280+4*i)=0xffffffff;
        REG32(GICD,0x380+4*i)=0xffffffff;
    }
    REG32(GICD,0x80)=0xffffffff;
#endif
    REG32(GICD, 0x180) = 1U << TIMER_IRQ;
    REG32(GICD, 0x280) = 1U << TIMER_IRQ;
    *(volatile uint8_t *)(GICD + 0x400 + TIMER_IRQ) = 0x80;
    REG32(GICC, 4) = 0xff; /* priority mask */
    REG32(GICC, 8) = 0;    /* binary point */
    REG32(GICD, 0x100) = 1U << TIMER_IRQ;
    REG32(GICD, 0) = 1;
    REG32(GICC, 0) = 1;
    __asm__ volatile("dsb sy; isb" : : : "memory");
    ops->abi = Q9A_TICKER_ABI;
    ops->interrupt_id = TIMER_IRQ;
    ops->period = frequency / hz;
    ops->acknowledge = acknowledge;
    ops->complete = complete;
    ops->arm = arm;
    ops->stop = stop;
    return 0;
}
