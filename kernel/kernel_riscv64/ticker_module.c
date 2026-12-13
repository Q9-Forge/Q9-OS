/* QEMU virt CLINT machine timer. The shared kernel owns interrupt dispatch. */
#include "../kernel_common/native/system.h"

#define Q9R_MTIMECMP ((volatile uint64_t *)(uintptr_t)UINT64_C(0x02004000))

static uint32_t acknowledge(void) { return 7U; }
static void complete(uint32_t token) { (void)token; }

static void arm(uint64_t deadline)
{
    *Q9R_MTIMECMP = deadline;
    __asm__ volatile("fence iorw, iorw; li t0, 128; csrs mie, t0; csrsi mstatus, 8"
                     ::: "t0", "memory");
}

static void stop(void)
{
    __asm__ volatile("csrci mstatus, 8; li t0, 128; csrc mie, t0"
                     ::: "t0", "memory");
    *Q9R_MTIMECMP = UINT64_MAX;
}

int q9a_ticker_start(uint32_t hz, struct q9a_ticker_ops *ops)
{
    if (!ops || !hz) return -1;
    /* QEMU virt's timebase-frequency is 10 MHz; rdtime is monotonic. */
    uint64_t frequency = UINT64_C(10000000);
    if (hz > frequency) return -1;
    stop();
    ops->abi = Q9A_TICKER_ABI;
    ops->interrupt_id = 7U;
    ops->period = frequency / hz;
    ops->acknowledge = acknowledge;
    ops->complete = complete;
    ops->arm = arm;
    ops->stop = stop;
    return 0;
}
