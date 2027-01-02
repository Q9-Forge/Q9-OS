/* UART0 byte driver. Line editing and path semantics stay in SCF. */
#include "q9char.h"
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))

static int control(void *port, uint32_t op)
{
    return op == Q9A_SS_READY ? (int)(REG((uintptr_t)port + 0x1c) & 255) : -208;
}

static int read_byte(void *port)
{
    return control(port, Q9A_SS_READY) ? (int)(REG(port) & 255) : Q9A_IO_AGAIN;
}

static void write_byte(void *port, unsigned char byte)
{
    while (((REG((uintptr_t)port + 0x1c) >> 16) & 255) >= 126) {}
    REG(port) = byte;
}

int q9_esp_uart_start(void *ctx, size_t size, const struct q9a_device_config *config,
                      struct q9a_char_ops *ops, const struct q9a_device_environment *env)
{
    (void)ctx;
    (void)size;
    (void)env;
    if (!config || !ops || config->port != 0x3ff40000U) return -225;
    *ops = (struct q9a_char_ops){Q9A_IO_ABI, (void *)(uintptr_t)config->port,
                                read_byte, write_byte, control, 0, 0, 0, 0};
    return 0;
}
