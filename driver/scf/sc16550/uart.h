/* 16550 byte operations. The bus binding supplies reg_read and reg_write
 * for a uart_bus and owns interrupt routing and synchronization. */
#ifndef Q9_UART_16550_H
#define Q9_UART_16550_H
enum {
    UART_DATA = 0, UART_IER = 1, UART_IIR = 2, UART_FCR = 2,
    UART_LCR = 3, UART_MCR = 4, UART_LSR = 5,
    IER_RX_AVAIL = 1, LSR_DR = 1, LSR_BREAK = 0x10, LSR_THRE = 0x20, MCR_OUT2 = 8
};

static inline void uart_init(uart_bus bus, uint16_t divisor, uint8_t modem)
{
    reg_write(bus, UART_IER, 0);
    reg_write(bus, UART_LCR, 0x80); /* divisor latch */
    reg_write(bus, UART_DATA, (uint8_t)divisor);
    reg_write(bus, UART_IER, (uint8_t)(divisor >> 8));
    reg_write(bus, UART_LCR, 3);   /* 8N1 */
    reg_write(bus, UART_FCR, 7);   /* enable and clear FIFOs */
    reg_write(bus, UART_MCR, 3 | modem); /* DTR and RTS */
}

static inline int uart_receive(uart_bus bus)
{
    if (!(reg_read(bus, UART_LSR) & LSR_DR)) return -1;
    return reg_read(bus, UART_DATA);
}

static inline void uart_transmit(uart_bus bus, uint8_t byte, uint32_t limit)
{
    while (!(reg_read(bus, UART_LSR) & LSR_THRE)) {
        if (limit && !--limit) break;
    }
    reg_write(bus, UART_DATA, byte);
}
#endif
