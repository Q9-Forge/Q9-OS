#pragma once
/* SD_BASE and BCM timing/barriers are supplied by the board driver. */
static uint32_t millis(void *context) { (void)context; return q9_bcm_millis(); }
static uint32_t read_register(void *context,unsigned offset)
{
    (void)context;
    uint32_t v=*(volatile uint32_t *)(uintptr_t)(SD_BASE+offset);
    q9_bcm_barrier();return v;
}
static void write_register(void *context,unsigned offset,uint32_t value)
{
    (void)context;
    q9_bcm_barrier();
    *(volatile uint32_t *)(uintptr_t)(SD_BASE+offset)=value;
    q9_bcm_barrier();
}
