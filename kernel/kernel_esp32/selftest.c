/* Exercise kernel call0 entry/return before starting the system programs. */
#include "q9x86_cpu.h"
#include "q9x86_task.h"
#include "q9x86_console.h"
#include "q9x86_sysglob.h"
static volatile uint32_t received;
static uint32_t kernel_task(void *argument)
{
    received=(uintptr_t)argument;
    return 0;
}
int Q9X_SelfTest(void)
{
    size_t before=Q9X_g.arena.free_size;
    uint32_t start=Q9X_g.sched.ticks;
    if(Q9X_TaskCreateKernel(kernel_task,(void *)0x51390042U,128,4096,"abi-test",0))return 1;
    while(received!=0x51390042U && Q9X_g.sched.ticks-start<100) Q9X_IrqWait();
    Q9X_IrqDisable();
    Q9X_TaskReap();
    if(received!=0x51390042U || Q9X_g.arena.free_size!=before)return 1;
    Q9X_KPrintf("Q9 ESP32: kernel call0 entry/return passed\n");
    return 0;
}
