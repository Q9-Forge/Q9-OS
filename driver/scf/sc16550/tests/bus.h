/* Small FIFO fixture with a four-slot software ring to force wrap and overflow. */
#define Q9_UART_RX_SIZE 4U
#define UART_TX_LIMIT 8U
#define UART_MODEM MCR_OUT2
struct uart_port {
    unsigned count, next, connected, enabled;
    uint8_t bytes[8];
};
typedef struct uart_port *uart_bus;
static unsigned lock;

static int bus_configure(uart_bus bus, const struct q9a_device_config *cfg,
                         uint32_t *clock, uint32_t *baud)
{
    (void)bus; (void)cfg; (void)clock; (void)baud;
    return 0;
}
static uint32_t irq_save(void) { assert(!lock); return lock++; }
static void irq_restore(uint32_t flags) { assert(lock); lock = flags; }
static int bus_connect(uart_bus bus) { return bus->connected = 1; }
static void bus_disconnect(uart_bus bus) { assert(!bus->enabled); bus->connected = 0; }
static uint8_t reg_read(uart_bus bus, unsigned reg)
{
    if (reg == 5) return 0x20 | (bus->next < bus->count);
    if (reg == 2) return bus->next == bus->count;
    assert(!reg && bus->next < bus->count);
    return bus->bytes[bus->next++];
}
static void reg_write(uart_bus bus, unsigned reg, uint8_t value)
{
    if (reg == 1) bus->enabled = value;
}
