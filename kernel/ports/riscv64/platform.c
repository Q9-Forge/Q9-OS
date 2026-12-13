/* Early QEMU virt console, before the SCF module is loaded. */
#include "../../../include/q9char.h"
#include "../../../driver/scf/sc16550/mmio.h"
#include "../../../driver/scf/sc16550/uart.h"

static struct uart_port boot_uart(void)
{
    return (struct uart_port){.base = 0x10000000, .stride = 1};
}

void q9r_uart_init(void)
{
    struct uart_port bus = boot_uart();
    uart_init(&bus, 2, 0); /* 3.6864 MHz / (16 * 115200) */
}

void q9r_uart_putc(unsigned char ch)
{
    struct uart_port bus = boot_uart();
    uart_transmit(&bus, ch, UART_TX_LIMIT);
}

int q9r_uart_getc(void)
{
    struct uart_port bus = boot_uart();
    return uart_receive(&bus);
}

void q9r_uart_puts(const char *text)
{
    while (*text) {
        if (*text == '\n') q9r_uart_putc('\r');
        q9r_uart_putc((unsigned char)*text++);
    }
}
