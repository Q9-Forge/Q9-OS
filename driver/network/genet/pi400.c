/* Optional BCM2711 discovery module. Only Q9D_PROBE touches hardware. */
#include "q9driver.h"
#include "bcm_board.h"
#include "probe.h"
#define GENET_BASE ((uintptr_t)0xfd580000)
static uint32_t read_register(void *ctx,unsigned offset)
{
    (void)ctx;
    uint32_t v=*(volatile uint32_t *)(GENET_BASE+offset);
    q9_bcm_barrier();
    return v;
}
static void write_register(void *ctx,unsigned offset,uint32_t value)
{
    (void)ctx;
    *(volatile uint32_t *)(GENET_BASE+offset)=value;
    q9_bcm_barrier();
}
static uint32_t millis(void *ctx) { (void)ctx;return q9_bcm_millis(); }
int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)state;
    if(op==Q9D_PROBE && a && n==sizeof(struct genet_phy)) {
        q9_bcm_clock_init();
        const struct genet_bus bus={NULL,read_register,write_register,millis};
        return genet_probe(&bus,(struct genet_phy *)a);
    }
    return -1;
}
