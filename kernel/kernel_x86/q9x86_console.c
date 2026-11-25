//-------------------------------------------------------------------------------------------------
// File:         q9x86_console.c
//
// Description:  Polled 16550 serial console (COM1) for kernel messages and the system shutdown
//               path.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants for GDT, PIC, PIT and UART values                        | cla
//---------+-----+--------------------------------------------------------------------------+------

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

#define IER_NONE      0x00U   /* no UART interrupts (polled output) */
#define LCR_DLAB      0x80U   /* divisor latch access */
#define LCR_8N1       0x03U   /* 8 data bits, no parity, 1 stop bit */
#define DIVISOR_115200 0x01U  /* divisor low byte for 115200 baud */
#define FCR_ENABLE_CLEAR 0xC7U /* FIFOs on, both cleared, 14-byte trigger */
#define MCR_DTR_RTS   0x03U
#define EXIT_PASSED   0x10U   /* debug exit device: QEMU exits with 2 * 0x10 + 1 = 33 */
#define EXIT_FAILED   0x11U   /* and with 2 * 0x11 + 1 = 35 */

//-------------------------------------------------------------------------------------------------
// Function:     uart_send
// Description:  Send one byte; gives up waiting after a bounded number of polls.
// Parameter:    uint8_t byte                     byte to send
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void uart_send(uint8_t byte)
{
    uint32_t spin;

    for (spin = 0U; spin < 100000U; ++spin) {
        if ((Q9X_In8(UART_LSR) & UART_LSR_THRE) != 0U)
            break;
    }
    Q9X_Out8(UART_DATA, byte);
}

//-------------------------------------------------------------------------------------------------
// Function:     console_putc
// Description:  Formatter callback: translate '\n' to CR LF.
// Parameter:    void *context                    register frame of the caller
//               char c                           character
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void console_putc(void *context, char c)
{
    (void)context;
    if (c == '\n')
        uart_send('\r');
    uart_send((uint8_t)c);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ConsoleInit
// Description:  Set up COM1 for 115200 baud, 8 data bits, no parity, 1 stop bit, FIFO on, UART
//               interrupts off (polled output).
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ConsoleInit(void)
{
    Q9X_Out8(UART_IER, IER_NONE);
    Q9X_Out8(UART_LCR, LCR_DLAB);          /* DLAB on: divisor access */
    Q9X_Out8(UART_DATA, DIVISOR_115200);         /* divisor 1 = 115200 baud */
    Q9X_Out8(UART_IER, IER_NONE);
    Q9X_Out8(UART_LCR, LCR_8N1);          /* 8N1, DLAB off */
    Q9X_Out8(UART_FCR, FCR_ENABLE_CLEAR);          /* enable and clear FIFOs */
    Q9X_Out8(UART_MCR, MCR_DTR_RTS);          /* DTR + RTS */
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ConsoleWrite
// Description:  Write a text buffer to the console.
// Parameter:    const char *text                 characters to write
//               uint32_t length                  number of characters
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ConsoleWrite(const char *text, uint32_t length)
{
    uint32_t flags = Q9X_IrqSave();

    while (length-- != 0U)
        console_putc(0, *text++);
    Q9X_IrqRestore(flags);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_KPrintf
// Description:  Formatted kernel message (format subset of q9x86_fmt.h). Interrupts are held off
//               so that one message is never interleaved with another.
// Parameter:    const char *format               format string ... - arguments
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_KPrintf(const char *format, ...)
{
    va_list args;
    uint32_t flags = Q9X_IrqSave();

    va_start(args, format);
    (void)Q9X_VFormat(console_putc, 0, format, args);
    va_end(args);
    Q9X_IrqRestore(flags);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_Shutdown
// Description:  Stop the system. The test build leaves QEMU through the isa-debug-exit device
//               (exit status 33 = passed, 35 = failed); otherwise the CPU is halted with
//               interrupts off.
// Parameter:    int failed                       non-zero for an abnormal stop
// Return:       void                             Never.
//-------------------------------------------------------------------------------------------------
void Q9X_Shutdown(int failed)
{
    Q9X_IrqDisable();
#ifdef Q9X_TEST_EXIT
    Q9X_Out8(DEBUG_EXIT_PORT, failed ? EXIT_FAILED : EXIT_PASSED);
#else
    (void)failed;
#endif
    for (;;)
        __asm__ volatile("cli; hlt");
}
