/* The fixed PC-client TIS aperture used by legacy LPC TPMs. */
#include "tis.h"
#include "q9raw.h"
#include "q9errno.h"
#include "pc_clock.h"

static unsigned opened;
static uint64_t epoch;
static uint32_t cycles_ms;

static uint8_t read_reg(void *context, unsigned reg)
{
    (void)context;
    return *(volatile uint8_t *)(uintptr_t)(0xfed40000U + reg);
}

static void write_reg(void *context, unsigned reg, uint8_t value)
{
    (void)context;
    *(volatile uint8_t *)(uintptr_t)(0xfed40000U + reg) = value;
}

static uint32_t millis(void *context)
{
    (void)context;
    return (uint32_t)((pc_cycles() - epoch) / cycles_ms);
}

int64_t q9a_driver_dispatch(void *state, uint64_t op, uintptr_t unit, uintptr_t arg)
{
    (void)state;
    if (op == Q9D_START) return 0;
    if (unit) return -Q9_ERR_BPNAM;
    switch (op) {
    case Q9_RAW_OPEN:
        if (arg != 1) return -Q9_ERR_BMODE;
        if (opened) return -Q9_ERR_DEVBSY;
        opened = 1;
        return 0;
    case Q9_RAW_CLOSE:
        opened = 0;
        return 0;
    case Q9D_READ: {
        struct q9_raw_span *span = (void *)arg;
        if (!opened) return -Q9_ERR_BPNUM;
        if (!span || span->count != sizeof(struct q9_tpm_info)) return -Q9_ERR_PARAM;
        struct q9_tpm_info info = {0};
        if (read_reg(NULL, 0xf00) != 255) {
            if (pc_calibrate(&epoch, &cycles_ms)) return -Q9_ERR_NOTRDY;
            struct q9_tpm_bus bus;
            bus.context = NULL;
            bus.read = read_reg;
            bus.write = write_reg;
            bus.millis = millis;
            q9_tpm_probe(&bus, &info);
        }
        for (unsigned i = 0; i < sizeof(info); ++i) span->bytes[i] = ((uint8_t *)&info)[i];
        return sizeof(info);
    }
    default:
        return -Q9_ERR_UNKSVC;
    }
}
