/* Q9 native 16550 character driver. Register access and driver logic are C.
   The descriptor supplies the MMIO base and register spacing. */
#include "../../../include/q9scf_native.h"

struct q9_16550_state {
    uintptr_t base;
    uint32_t stride;
};

static uint8_t reg_read(const struct q9_16550_state *state, unsigned int reg)
{
    return *(volatile uint8_t *)(state->base + (uintptr_t)reg * state->stride);
}

static void reg_write(const struct q9_16550_state *state, unsigned int reg, uint8_t value)
{
    *(volatile uint8_t *)(state->base + (uintptr_t)reg * state->stride) = value;
}

typedef const struct q9_16550_state *uart_bus;
#include "uart.h"

static int read_byte(void *context)
{
    int byte = uart_receive(context);
    return byte < 0 ? Q9A_IO_AGAIN : byte;
}

static void write_byte(void *context, unsigned char byte)
{
    uart_transmit(context, byte, 0);
}

int q9a_16550_start(void *context, size_t context_size,
                    const struct q9a_device_config *config,
                    struct q9a_char_ops *ops,
                    const struct q9a_device_environment *environment)
{
    (void)environment;
    if (!context || context_size < sizeof(struct q9_16550_state) || !config || !ops ||
        !config->port || !config->baud || config->baud > 4000000U || !config->clock)
        return -225;

    uint32_t stride = config->stride ? config->stride : 1U;
    if ((uintptr_t)config->port > UINTPTR_MAX - (uintptr_t)7U * stride) return -225;

    uint64_t divisor = ((uint64_t)config->clock + 8U * config->baud) /
                       (16U * config->baud);
    if (!divisor || divisor > UINT16_MAX) return -225;

    struct q9_16550_state *state = context;
    state->base = (uintptr_t)config->port;
    state->stride = stride;

    uart_init(state, (uint16_t)divisor, 0);

    ops->abi = Q9A_IO_ABI;
    ops->state = state;
    ops->read = read_byte;
    ops->write = write_byte;
    ops->control = 0;
    ops->get_status=0;ops->write_span = 0;
    return 0;
}
