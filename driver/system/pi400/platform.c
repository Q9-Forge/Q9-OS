/* Pi services run as a boot-resident platform module. */
#include "boot_environment.h"
static void idle(void) { __asm__ volatile("msr daifclr, #2; yield; msr daifset, #2" ::: "memory"); }
static void power(uint64_t operation)
{
    if(operation==Q9A_POWER_RESET) {
        *(volatile uint32_t *)(uintptr_t)0xfe100024=0x5a000020;
        *(volatile uint32_t *)(uintptr_t)0xfe10001c=0x5a000020;
    }
    for(;;) __asm__ volatile("wfe");
}
static int firmware_call(volatile uint32_t *message)
{
    uint32_t address=(uint32_t)(uintptr_t)message|8;
    volatile uint32_t *status=(void *)(uintptr_t)0xfe00b898;
    for(unsigned timeout=0;timeout<10000000;timeout++) if(!(*status&0x80000000)) {
        __asm__ volatile("dsb sy":::"memory");
        *(volatile uint32_t *)(uintptr_t)0xfe00b8a0=address;
        for(unsigned wait=0;wait<10000000;wait++) if(!(*status&0x40000000) &&
            *(volatile uint32_t *)(uintptr_t)0xfe00b880==address) {
            __asm__ volatile("dsb sy":::"memory");return message[1]==0x80000000;
        }
        return 0;
    }
    return 0;
}
int q9a_platform_start(struct q9a_platform_ops *ops)
{
    *ops=(struct q9a_platform_ops){Q9A_PLATFORM_ABI,idle,power,firmware_call};return 0;
}
