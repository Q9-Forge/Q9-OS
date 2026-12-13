/* Pi services run as a boot-resident platform module. */
#include "boot_environment.h"
#include "pi400/native/mailbox.h"
#include "arm_clock.h"
static void idle(void) { __asm__ volatile("msr daifclr, #2; yield; msr daifset, #2" ::: "memory"); }
static void power(uint64_t operation)
{
    if(operation==Q9A_POWER_RESET) {
        *(volatile uint32_t *)(uintptr_t)0xfe100024=0x5a000020;
        *(volatile uint32_t *)(uintptr_t)0xfe10001c=0x5a000020;
    }
    for(;;) __asm__ volatile("wfe");
}
int q9a_platform_start(struct q9a_platform_ops *ops)
{
    q9_pi_request_arm_clock(q9_pi_property_call);
    *ops=(struct q9a_platform_ops){Q9A_PLATFORM_ABI,idle,power,q9_pi_property_call};return 0;
}
