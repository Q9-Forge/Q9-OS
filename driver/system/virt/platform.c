/* QEMU virt platform services, separate from the shared ARM64 kernel. */
#include "boot_environment.h"
static void idle(void) { __asm__ volatile("msr daifclr, #2; wfi; msr daifset, #2" ::: "memory"); }
static void power(uint64_t operation)
{
    register uint64_t function __asm__("x0")=operation==Q9A_POWER_RESET?0x84000009:0x84000008;
    __asm__ volatile("hvc #0" : "+r"(function) :: "x1","x2","x3","memory");
}
int q9a_platform_start(struct q9a_platform_ops *ops)
{
    *ops=(struct q9a_platform_ops){Q9A_PLATFORM_ABI,idle,power,0};return 0;
}
