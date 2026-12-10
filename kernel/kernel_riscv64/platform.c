/* QEMU virt's memory-mapped NS16550 console. All register access is C MMIO. */
#include <stdint.h>

#define Q9R_UART_BASE UINT64_C(0x10000000)
#define UART_RBR_THR_DLL 0U
#define UART_IER_DLM 1U
#define UART_FCR_IIR 2U
#define UART_LCR 3U
#define UART_MCR 4U
#define UART_LSR 5U
#define UART_LSR_DR 0x01U
#define UART_LSR_THRE 0x20U
#define UART_LCR_DLAB 0x80U

static volatile uint8_t *uart_reg(unsigned int reg)
{
    return (volatile uint8_t *)(uintptr_t)(Q9R_UART_BASE + reg);
}

void q9r_uart_init(void)
{
    *uart_reg(UART_IER_DLM) = 0;
    *uart_reg(UART_LCR) = UART_LCR_DLAB;
    *uart_reg(UART_RBR_THR_DLL) = 2; /* 3.6864 MHz / (16 * 115200) */
    *uart_reg(UART_IER_DLM) = 0;
    *uart_reg(UART_LCR) = 0x03;       /* 8N1 */
    *uart_reg(UART_FCR_IIR) = 0x07;   /* enable and clear FIFOs */
    *uart_reg(UART_MCR) = 0x03;
}

void q9r_uart_putc(unsigned char ch)
{
    while (!(*uart_reg(UART_LSR) & UART_LSR_THRE)) { }
    *uart_reg(UART_RBR_THR_DLL) = ch;
}

int q9r_uart_getc(void)
{
    if (!(*uart_reg(UART_LSR) & UART_LSR_DR)) return -1;
    return *uart_reg(UART_RBR_THR_DLL);
}

void q9r_uart_puts(const char *text)
{
    while (*text) {
        if (*text == '\n') q9r_uart_putc('\r');
        q9r_uart_putc((unsigned char)*text++);
    }
}
