/* QEMU virt PL031 real-time clock; independent of the scheduler's ticker. */
#include "system.h"
#define RTC ((uintptr_t)0x09010000)
#define REG(offset) (*(volatile uint32_t *)(RTC+(offset)))
static uint32_t read_clock(void) { return REG(0); }
static void write_clock(uint32_t seconds)
{ REG(8)=seconds; __asm__ volatile("dsb sy" : : : "memory"); }
int q9a_rtc_start(struct q9a_rtc_ops *ops)
{
    if (!ops || REG(0xfe0)!=0x31 || REG(0xfe4)!=0x10 || REG(0xfe8)!=0x14 ||
        REG(0xff0)!=0x0d || REG(0xff4)!=0xf0 || REG(0xff8)!=0x05 || REG(0xffc)!=0xb1) return -1;
    REG(0x10)=0; REG(0x1c)=1; /* No RTC alarms or interrupts in this driver. */
    ops->abi=Q9A_RTC_ABI; ops->read=read_clock; ops->write=write_clock;
    return 0;
}
