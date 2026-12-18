/* PC COM port and interrupt-controller binding. The UART state begins
 * with this bus object so Q$Irq passes the driver context back unchanged. */
#include "port_io.h"
#ifndef Q9_UART_POLL_ONLY
#include "q9iosvc_32.h"
#include "q9k_svcnum.h"
#include "q9k_port_api.h"

#define Q9_UART_RX_SIZE 8192U
#endif
#define UART_TX_LIMIT 100000U
#define UART_MODEM MCR_OUT2
#define PIC1_DATA 0x21U

struct uart_port { uint16_t port; uint8_t irq, installed; };
typedef struct uart_port *uart_bus;
extern uint32_t char_kcall(void *) __attribute__((visibility("hidden")));
extern void char_irq_stub(void) __attribute__((visibility("hidden")));

static inline int bus_configure(uart_bus bus, const struct q9a_device_config *config,
                         uint32_t *clock, uint32_t *baud)
{
    if (config->port > 0xfff8U) return -225;
    bus->port = config->port ? (uint16_t)config->port : 0x3f8;
    bus->irq = bus->port == 0x2f8 ? 3 : 4;
    bus->installed = 0;
    if (!*clock) *clock = 1843200;
    if (!*baud) *baud = 115200;
    return 0;
}

static uint8_t reg_read(uart_bus bus, unsigned reg) { return inb(bus->port + reg); }
static void reg_write(uart_bus bus, unsigned reg, uint8_t value) { outb(bus->port + reg, value); }

#ifndef Q9_UART_POLL_ONLY
static uint32_t irq_save(void)
{
    uint32_t flags;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint32_t flags)
{
    __asm__ volatile("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
}

static void put16(uint8_t *p, uint32_t off, uint16_t v)
{
    p[off + 0U] = (uint8_t)(v & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put32(uint8_t *p, uint32_t off, uint32_t v)
{
    p[off + 0U] = (uint8_t)(v & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 2U] = (uint8_t)((v >> 16) & 0xFFU);
    p[off + 3U] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint32_t register_irq(struct uart_port *bus, void *entry)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t i;

    for (i = 0U; i < Q9X_PB_MAXSIZE; ++i)
        b[i] = 0U;
    put16(b, Q9_PB_CODE, Q9_SVC_IRQ);
    put16(b, Q9_PB_EDITION, 1U);
    put32(b, Q9_PB_PARAM_SIZE, Q9X_IRQ_SIZE);
    put16(b, Q9X_IRQ_VECTOR, (uint16_t)(Q9X_VEC_IRQ_BASE + bus->irq));
    put16(b, Q9X_IRQ_PRIORITY, 10U);
    put32(b, Q9X_IRQ_ENTRY, (uint32_t)(uintptr_t)entry);
    put32(b, Q9X_IRQ_STATICS, (uint32_t)(uintptr_t)bus);
    return char_kcall(b);
}

static int bus_connect(uart_bus bus)
{
    if (register_irq(bus, char_irq_stub)) return 0; /* Poll if no IRQ is available. */
    bus->installed = 1;
    uint32_t flags = irq_save();
    outb(PIC1_DATA, (uint8_t)(inb(PIC1_DATA) & ~(1U << bus->irq)));
    irq_restore(flags);
    return 1;
}

static void bus_disconnect(uart_bus bus)
{
    if (bus->installed) {
        (void)register_irq(bus, 0);
        bus->installed = 0;
    }
}
#endif
