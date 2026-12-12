/* Q9 native 16550 character driver. Register access and driver logic are C.
   The descriptor supplies the MMIO base and register spacing. */
#include "../../../kernel/kernel_arm64/io.h"

#define UART_RBR_THR_DLL 0U
#define UART_IER_DLM     1U
#define UART_IIR_FCR     2U
#define UART_LCR         3U
#define UART_MCR         4U
#define UART_LSR         5U
#define UART_LSR_DR      0x01U
#define UART_LSR_THRE    0x20U
#define UART_LCR_DLAB    0x80U
#define UART_LCR_8N1     0x03U
#define UART_FCR_ENABLE_CLEAR 0x07U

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

static int read_byte(void *context)
{
    struct q9_16550_state *state = context;
    if (!(reg_read(state, UART_LSR) & UART_LSR_DR)) return Q9A_IO_AGAIN;
    return reg_read(state, UART_RBR_THR_DLL);
}

static void write_byte(void *context, unsigned char byte)
{
    struct q9_16550_state *state = context;
    while (!(reg_read(state, UART_LSR) & UART_LSR_THRE)) { }
    reg_write(state, UART_RBR_THR_DLL, byte);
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

    /* Poll RX and TX: the QEMU console needs no interrupt-controller glue. */
    reg_write(state, UART_IER_DLM, 0U);
    reg_write(state, UART_LCR, UART_LCR_DLAB);
    reg_write(state, UART_RBR_THR_DLL, (uint8_t)divisor);
    reg_write(state, UART_IER_DLM, (uint8_t)(divisor >> 8));
    reg_write(state, UART_LCR, UART_LCR_8N1);
    reg_write(state, UART_IIR_FCR, UART_FCR_ENABLE_CLEAR);
    reg_write(state, UART_MCR, 0x03U); /* DTR and RTS */

    ops->abi = Q9A_IO_ABI;
    ops->state = state;
    ops->read = read_byte;
    ops->write = write_byte;
    ops->control = 0;
    ops->get_status=0;ops->write_span = 0;
    return 0;
}
