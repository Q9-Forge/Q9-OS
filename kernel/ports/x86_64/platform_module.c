#include "boot_environment.h"
#include "port_io.h"

static void idle(void)
{
    __asm__ volatile("sti; hlt; cli" ::: "memory");
}
static void power(uint64_t op)
{
    if(op==Q9A_POWER_RESET) outb(0x64,0xfe);
    else outb(0xf4,0);
}
int q9a_platform_start(struct q9a_platform_ops *ops)
{
    if(!ops) return -1;
    ops->abi=Q9A_PLATFORM_ABI;
    ops->idle=idle;
    ops->power=power;
    ops->firmware_call=0;
    return 0;
}
