/* Polled MMIO binding. Register spacing comes from the device descriptor. */
#define UART_TX_LIMIT 0U
#define UART_MODEM 0U
struct uart_port { uintptr_t base; uint32_t stride; };
typedef struct uart_port *uart_bus;

static inline int bus_configure(uart_bus bus, const struct q9a_device_config *config,
                         uint32_t *clock, uint32_t *baud)
{
    (void)clock;
    (void)baud;
    unsigned stride = config->stride ? config->stride : 1U;
    if (!config->port || config->port > UINTPTR_MAX ||
        stride > (UINTPTR_MAX - (uintptr_t)config->port) / 7U) return -225;
    bus->base = (uintptr_t)config->port;
    bus->stride = stride;
    return 0;
}

static inline uint8_t reg_read(uart_bus bus, unsigned reg)
{
    return *(volatile uint8_t *)(bus->base + (uintptr_t)reg * bus->stride);
}

static inline void reg_write(uart_bus bus, unsigned reg, uint8_t value)
{
    *(volatile uint8_t *)(bus->base + (uintptr_t)reg * bus->stride) = value;
}
