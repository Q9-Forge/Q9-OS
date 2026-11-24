/*
 * File:        q9x86_console.c
 * Description: Polled 16550 serial console (COM1) for kernel messages
 *              and the system shutdown path.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#include "q9x86_console.h"
#include "q9x86_cpu.h"
#include "q9x86_fmt.h"

#define COM1            0x3F8U
#define UART_DATA       (COM1 + 0U)     /* data / divisor low (DLAB) */
#define UART_IER        (COM1 + 1U)     /* interrupt enable / divisor high */
#define UART_FCR        (COM1 + 2U)     /* FIFO control */
#define UART_LCR        (COM1 + 3U)     /* line control */
#define UART_MCR        (COM1 + 4U)     /* modem control */
#define UART_LSR        (COM1 + 5U)     /* line status */
#define UART_LSR_THRE   0x20U           /* transmit holding register empty */

#define DEBUG_EXIT_PORT 0xF4U           /* QEMU isa-debug-exit device */

/* Send one byte; gives up waiting after a bounded number of polls. */
static void uart_send(uint8_t byte)
{
    uint32_t spin;

    for (spin = 0U; spin < 100000U; ++spin) {
        if ((Q9X_In8(UART_LSR) & UART_LSR_THRE) != 0U)
            break;
    }
    Q9X_Out8(UART_DATA, byte);
}

/* Formatter callback: translate '\n' to CR LF. */
static void console_putc(void *context, char c)
{
    (void)context;
    if (c == '\n')
        uart_send('\r');
    uart_send((uint8_t)c);
}

/*
 * Q9X_ConsoleInit
 * Set up COM1 for 115200 baud, 8 data bits, no parity, 1 stop bit,
 * FIFO on, UART interrupts off (polled output).
 *
 * Parameters:
 *   None.
 * Returns:
 *   Nothing.
 */
void Q9X_ConsoleInit(void)
{
    Q9X_Out8(UART_IER, 0x00U);
    Q9X_Out8(UART_LCR, 0x80U);          /* DLAB on: divisor access */
    Q9X_Out8(UART_DATA, 0x01U);         /* divisor 1 = 115200 baud */
    Q9X_Out8(UART_IER, 0x00U);
    Q9X_Out8(UART_LCR, 0x03U);          /* 8N1, DLAB off */
    Q9X_Out8(UART_FCR, 0xC7U);          /* enable and clear FIFOs */
    Q9X_Out8(UART_MCR, 0x03U);          /* DTR + RTS */
}

/*
 * Q9X_ConsoleWrite
 * Write a text buffer to the console.
 *
 * Parameters:
 *   text   - characters to write
 *   length - number of characters
 * Returns:
 *   Nothing.
 */
void Q9X_ConsoleWrite(const char *text, uint32_t length)
{
    uint32_t flags = Q9X_IrqSave();

    while (length-- != 0U)
        console_putc(0, *text++);
    Q9X_IrqRestore(flags);
}

/*
 * Q9X_KPrintf
 * Formatted kernel message (format subset of q9x86_fmt.h). Interrupts
 * are held off so that one message is never interleaved with another.
 *
 * Parameters:
 *   format - format string
 *   ...    - arguments
 * Returns:
 *   Nothing.
 */
void Q9X_KPrintf(const char *format, ...)
{
    va_list args;
    uint32_t flags = Q9X_IrqSave();

    va_start(args, format);
    (void)Q9X_VFormat(console_putc, 0, format, args);
    va_end(args);
    Q9X_IrqRestore(flags);
}

/*
 * Q9X_Shutdown
 * Stop the system. The test build leaves QEMU through the
 * isa-debug-exit device (exit status 33 = passed, 35 = failed);
 * otherwise the CPU is halted with interrupts off.
 *
 * Parameters:
 *   failed - non-zero for an abnormal stop
 * Returns:
 *   Never.
 */
void Q9X_Shutdown(int failed)
{
    Q9X_IrqDisable();
#ifdef Q9X_TEST_EXIT
    Q9X_Out8(DEBUG_EXIT_PORT, failed ? 0x11U : 0x10U);
#else
    (void)failed;
#endif
    for (;;)
        __asm__ volatile("cli; hlt");
}
