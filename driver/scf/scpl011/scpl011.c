/* Descriptor-configured QEMU virt PL011 byte driver. No mutable module data. */
#include "io.h"
struct state { uintptr_t port; };
static uint32_t reg(struct state *s, unsigned int offset) { return *(volatile uint32_t *)(s->port + offset); }
static void wr(struct state *s, unsigned int offset, uint32_t value) { *(volatile uint32_t *)(s->port + offset) = value; }
static int read_byte(void *ctx) { struct state *s = ctx; return reg(s, 0x18) & (1U << 4) ? -1 : (int)(reg(s, 0) & 255U); }
static void write_byte(void *ctx, unsigned char c) { struct state *s = ctx; while (reg(s, 0x18) & (1U << 5)) { } wr(s, 0, c); }
static int control(void *ctx, unsigned int op)
{
    struct state *s = ctx;
    if (op == Q9A_SS_READY) return (reg(s, 0x18) & (1U << 4)) ? 0 : 1;
    return -208;
}
int q9a_pl011_start(void *ctx, size_t size, const struct q9a_device_config *config, struct q9a_char_ops *ops, const struct q9a_device_environment *environment)
{
    (void)environment;ops->control=control;ops->get_status=0;ops->write_span=0;
    /* Validate this machine profile before touching MMIO. IRQ is retained for
       future interrupt-driven input; this driver currently uses polling. */
    if (size < sizeof(struct state) || config->port != 0x09000000 || config->irq != 33 ||
        config->clock != 24000000 || !config->baud || config->baud > config->clock / 16) return -225;
    uint64_t divisor = ((uint64_t)config->clock * 4 + config->baud / 2) / config->baud;
    if (divisor < 64 || divisor / 64 > 65535) return -225;
    struct state *s = ctx; s->port = (uintptr_t)config->port;
    while (reg(s, 0x18) & (1U << 3)) { } /* drain transmitter before reconfiguration */
    wr(s, 0x30, 0); wr(s, 0x38, 0); wr(s, 0x44, 0x7ff);
    wr(s, 0x24, (uint32_t)(divisor / 64)); wr(s, 0x28, (uint32_t)(divisor % 64));
    wr(s, 0x2c, 0x70); wr(s, 0x30, 0x301); /* 8N1, FIFOs, RX/TX enabled */
    ops->abi = Q9A_IO_ABI; ops->state = s; ops->read = read_byte; ops->write = write_byte; return 0;
}
