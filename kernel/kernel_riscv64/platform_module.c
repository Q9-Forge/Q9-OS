/* QEMU virt M-mode platform services exposed to the shared 64-bit kernel. */
#include "../kernel_common/native/boot_environment.h"

static void idle(void)
{
    __asm__ volatile("csrsi mstatus, 8; wfi; csrci mstatus, 8" ::: "memory");
}

static void power(uint64_t operation)
{
    volatile uint32_t *test = (volatile uint32_t *)(uintptr_t)UINT64_C(0x00100000);
    *test = operation == Q9A_POWER_RESET ? 0x5555U : 0x3333U;
}

int q9a_platform_start(struct q9a_platform_ops *ops)
{
    if (!ops) return -1;
    ops->abi = Q9A_PLATFORM_ABI;
    ops->idle = idle;
    ops->power = power;
    ops->firmware_call = 0;
    return 0;
}
