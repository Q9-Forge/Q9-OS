//-------------------------------------------------------------------------------------------------
// File:         q9sc16550_x86.c
//
// Description:  x86 16550 UART SCF driver (module "sc16550"): supports COM1 (0x3F8 / IRQ4) and
//               COM2 (0x2F8 / IRQ3) with an IRQ-fed 512-byte RX ring buffer plus LSR polling
//               fallback so no characters are lost under QEMU serial pipes. Position-independent
//               code without global variables.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9sc16550_x86.h"
#include "q9iosvc_x86.h"
#include "q9x86_svcnum.h"

#define UART_DATA       0U              // RBR / THR / DLL
#define UART_IER        1U              // interrupt enable / DLM
#define UART_IIR        2U              // interrupt identification (read)
#define UART_FCR        2U              // FIFO control (write)
#define UART_LCR        3U              // line control
#define UART_MCR        4U              // modem control
#define UART_LSR        5U              // line status

#define LSR_DR          0x01U           // data ready
#define LSR_THRE        0x20U           // transmitter holding register empty
#define IER_RX_AVAIL    0x01U           // enable received data available interrupt
#define LCR_DLAB        0x80U
#define LCR_8N1         0x03U
#define FCR_ENABLE_CLR  0xC7U           // enable FIFOs, clear RX/TX, 14-byte threshold
#define MCR_DTR_RTS_OUT2 0x0BU          // DTR + RTS + OUT2 (routes IRQ on PC UART)

#define PIC1_DATA       0x21U
#define IRQ_BASE_VEC    0x20U
#define ERR_NOTME       0xB0U

#pragma GCC visibility push(hidden)

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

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

//-------------------------------------------------------------------------------------------------
// Function:     drain_rx
// Description:  Drain all available bytes from the 16550 RX FIFO into the ring buffer.
// Parameter:    Q9U16550_State *st               driver state
// Return:       uint32_t                         number of bytes drained
//-------------------------------------------------------------------------------------------------
static uint32_t drain_rx(Q9U16550_State *st)
{
    uint32_t count = 0U;

    while ((inb((uint16_t)(st->port + UART_LSR)) & LSR_DR) != 0U) {
        uint8_t ch = inb((uint16_t)(st->port + UART_DATA));
        uint32_t next = (st->rx_head + 1U) & Q9U16550_RX_MASK;
        if (next != st->rx_tail) {
            st->rx_buf[st->rx_head] = ch;
            st->rx_head = next;
        }
        ++count;
    }
    return count;
}

//-------------------------------------------------------------------------------------------------
// Function:     register_irq
// Description:  Install or remove the UART IRQ handler via Q$Irq.
// Parameter:    Q9U16550_State *st               driver state
//               void *entry                      ISR entry address, or 0 to remove
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t register_irq(Q9U16550_State *st, void *entry)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t i;

    for (i = 0U; i < Q9X_PB_MAXSIZE; ++i)
        b[i] = 0U;
    put16(b, Q9_PB_CODE, Q9_SVC_IRQ);
    put16(b, Q9_PB_EDITION, 1U);
    put32(b, Q9_PB_PARAM_SIZE, Q9X_IRQ_SIZE);
    put16(b, Q9X_IRQ_VECTOR, (uint16_t)(IRQ_BASE_VEC + st->irq));
    put16(b, Q9X_IRQ_PRIORITY, 10U);
    put32(b, Q9X_IRQ_ENTRY, (uint32_t)(uintptr_t)entry);
    put32(b, Q9X_IRQ_STATICS, (uint32_t)(uintptr_t)st);
    return q9u16550_kcall(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_isr
// Description:  IRQ handler called by kernel on COM1/COM2 receive interrupt.
// Parameter:    Q9U16550_State *st               driver state
// Return:       uint32_t                         0 if claimed, ERR_NOTME otherwise
//-------------------------------------------------------------------------------------------------
uint32_t q9u16550_isr(Q9U16550_State *st)
{
    uint8_t iir;
    uint32_t drained;

    if (st == 0 || st->port == 0U)
        return ERR_NOTME;
    iir = inb((uint16_t)(st->port + UART_IIR));
    drained = drain_rx(st);
    if ((iir & 0x01U) != 0U && drained == 0U)
        return ERR_NOTME;
    return 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_init
// Description:  Initialize the 16550 UART (115200 8N1, FIFO on) and register the RX interrupt.
// Parameter:    void *drv_globals                Q9U16550_State *
//               Q9_DevList *dev                  device table entry
// Return:       uint32_t                         0
//-------------------------------------------------------------------------------------------------
uint32_t q9u16550_init(void *drv_globals, Q9_DevList *dev)
{
    Q9U16550_State *st = (Q9U16550_State *)drv_globals;
    uint16_t port = (uint16_t)(uintptr_t)dev->port;
    uint32_t flags;

    if (port == 0U)
        port = 0x3F8U;
    st->port = port;
    st->irq = (port == 0x2F8U) ? 3U : 4U;
    st->rx_head = 0U;
    st->rx_tail = 0U;
    st->irq_installed = 0U;

    flags = irq_save();
    outb((uint16_t)(port + UART_IER), 0x00U);
    outb((uint16_t)(port + UART_LCR), LCR_DLAB);
    outb((uint16_t)(port + UART_DATA), 0x01U);      // 115200 baud
    outb((uint16_t)(port + UART_IER), 0x00U);
    outb((uint16_t)(port + UART_LCR), LCR_8N1);
    outb((uint16_t)(port + UART_FCR), FCR_ENABLE_CLR);
    outb((uint16_t)(port + UART_MCR), MCR_DTR_RTS_OUT2);
    irq_restore(flags);

    if (st->isr_entry != 0 && register_irq(st, st->isr_entry) == 0U) {
        st->irq_installed = 1U;
        flags = irq_save();
        outb(PIC1_DATA, (uint8_t)(inb(PIC1_DATA) & ~(1U << st->irq)));
        outb((uint16_t)(port + UART_IER), IER_RX_AVAIL);
        irq_restore(flags);
    }
    return 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_term
// Description:  Disable UART RX interrupts and unregister the IRQ handler.
// Parameter:    void *drv_globals                Q9U16550_State *
//               Q9_DevList *dev                  device table entry
// Return:       uint32_t                         0
//-------------------------------------------------------------------------------------------------
uint32_t q9u16550_term(void *drv_globals, Q9_DevList *dev)
{
    Q9U16550_State *st = (Q9U16550_State *)drv_globals;
    uint32_t flags;

    (void)dev;
    flags = irq_save();
    if (st->port != 0U)
        outb((uint16_t)(st->port + UART_IER), 0x00U);
    irq_restore(flags);
    if (st->irq_installed) {
        (void)register_irq(st, 0);
        st->irq_installed = 0U;
    }
    return 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_read
// Description:  Pop one received byte from the RX ring buffer (after draining any pending FIFO).
// Parameter:    void *drv_globals                Q9U16550_State *
//               Q9_DevList *dev                  device table entry
// Return:       int32_t                          0..255 or Q9_SCFDRV_AGAIN
//-------------------------------------------------------------------------------------------------
int32_t q9u16550_read(void *drv_globals, Q9_DevList *dev)
{
    Q9U16550_State *st = (Q9U16550_State *)drv_globals;
    uint32_t flags;
    int32_t res = Q9_SCFDRV_AGAIN;

    (void)dev;
    flags = irq_save();
    (void)drain_rx(st);
    if (st->rx_tail != st->rx_head) {
        res = (int32_t)st->rx_buf[st->rx_tail];
        st->rx_tail = (st->rx_tail + 1U) & Q9U16550_RX_MASK;
    }
    irq_restore(flags);
    return res;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_write
// Description:  Transmit one byte on the 16550 UART with bounded THRE polling.
// Parameter:    void *drv_globals                Q9U16550_State *
//               Q9_DevList *dev                  device table entry
//               uint8_t ch                       byte to send
// Return:       uint32_t                         0
//-------------------------------------------------------------------------------------------------
uint32_t q9u16550_write(void *drv_globals, Q9_DevList *dev, uint8_t ch)
{
    Q9U16550_State *st = (Q9U16550_State *)drv_globals;
    uint32_t spin;

    (void)dev;
    for (spin = 0U; spin < 100000U; ++spin) {
        if ((inb((uint16_t)(st->port + UART_LSR)) & LSR_THRE) != 0U)
            break;
    }
    outb((uint16_t)(st->port + UART_DATA), ch);
    return 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9u16550_ready
// Description:  Return the number of bytes buffered and ready to read.
// Parameter:    void *drv_globals                Q9U16550_State *
//               Q9_DevList *dev                  device table entry
// Return:       int32_t                          number of bytes ready
//-------------------------------------------------------------------------------------------------
int32_t q9u16550_ready(void *drv_globals, Q9_DevList *dev)
{
    Q9U16550_State *st = (Q9U16550_State *)drv_globals;
    uint32_t flags;
    uint32_t avail;

    (void)dev;
    flags = irq_save();
    (void)drain_rx(st);
    avail = (st->rx_head - st->rx_tail) & Q9U16550_RX_MASK;
    irq_restore(flags);
    return (int32_t)avail;
}

#pragma GCC visibility pop
