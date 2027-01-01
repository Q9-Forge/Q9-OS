/* Shared 16550 driver. The bus supplies register access and optional IRQ hooks. */
#include "../../../include/q9char.h"
#ifndef Q9_UART_BUS
#define Q9_UART_BUS "mmio.h"
#endif
#include Q9_UART_BUS
#include "uart.h"

struct uart_state {
    struct uart_port bus;
#ifdef Q9_UART_RX_SIZE
    volatile uint32_t head, tail;
    uint8_t bytes[Q9_UART_RX_SIZE];
#endif
};

#ifdef Q9_UART_RX_SIZE
#define RX_MASK (Q9_UART_RX_SIZE - 1U)
_Static_assert(Q9_UART_RX_SIZE >= 2 && !(Q9_UART_RX_SIZE & RX_MASK), "ring size");

/* Always empty the FIFO, even when the software queue is full. */
static unsigned drain(struct uart_state *s)
{
    unsigned count = 0;
    int c;
    while ((c = uart_receive(&s->bus)) >= 0) {
        unsigned next = (s->head + 1U) & RX_MASK;
        if (next != s->tail) {
            s->bytes[s->head] = (uint8_t)c;
            s->head = next;
        }
        ++count;
    }
    return count;
}

uint32_t q9_uart_interrupt(struct uart_state *s)
{
    unsigned pending = !(reg_read(&s->bus, UART_IIR) & 1U);
    return drain(s) || pending ? 0 : 0xb0; /* Not my interrupt. */
}

static void stop(void *ctx)
{
    struct uart_state *s = ctx;
    uint32_t flags = irq_save();
    reg_write(&s->bus, UART_IER, 0);
    irq_restore(flags);
    bus_disconnect(&s->bus);
}
#endif

static int read_byte(void *ctx)
{
    struct uart_state *s = ctx;
#ifdef Q9_UART_RX_SIZE
    uint32_t flags = irq_save();
    drain(s);
    int c = -1;
    if (s->tail != s->head) {
        c = s->bytes[s->tail];
        s->tail = (s->tail + 1U) & RX_MASK;
    }
    irq_restore(flags);
#else
    int c = uart_receive(&s->bus);
#endif
    return c < 0 ? Q9A_IO_AGAIN : c;
}

static int control(void *ctx, uint32_t op)
{
    struct uart_state *s = ctx;
    if (op != Q9A_SS_READY) return -208;
#ifdef Q9_UART_RX_SIZE
    uint32_t flags = irq_save();
    drain(s);
    int count = (s->head - s->tail) & RX_MASK;
    irq_restore(flags);
    return count;
#else
    return !!(reg_read(&s->bus, UART_LSR) & LSR_DR);
#endif
}

static void write_byte(void *ctx, unsigned char byte)
{
    struct uart_state *s = ctx;
    uart_transmit(&s->bus, byte, UART_TX_LIMIT);
}

int q9a_16550_start(void *context, size_t size, const struct q9a_device_config *config,
                    struct q9a_char_ops *ops, const struct q9a_device_environment *env)
{
    struct uart_state *s = context;
    if (!s || size < sizeof(*s) || !config || !ops) return -225;
    uint32_t clock = config->clock, baud = config->baud;
    if (bus_configure(&s->bus, config, &clock, &baud) ||
        !clock || !baud || baud > 4000000U) return -225;
    /* Round to the nearest divisor without overflowing a 32-bit clock. */
    uint32_t rate = 16U * baud;
    uint32_t divisor = clock / rate + (clock % rate >= rate / 2);
    if (!divisor || divisor > UINT16_MAX) return -225;

#ifdef Q9_UART_RX_SIZE
    if (!env || !env->terminate) return -225;
    *env->terminate = stop;
    s->head = s->tail = 0;
    uint32_t flags = irq_save();
#else
    (void)env;
#endif
    uart_init(&s->bus, (uint16_t)divisor, UART_MODEM);
#ifdef Q9_UART_RX_SIZE
    irq_restore(flags);
    if (bus_connect(&s->bus)) reg_write(&s->bus, UART_IER, IER_RX_AVAIL);
#endif
    *ops = (struct q9a_char_ops){Q9A_IO_ABI, s, read_byte, write_byte, control, 0, 0, 0, 0};
    return 0;
}
