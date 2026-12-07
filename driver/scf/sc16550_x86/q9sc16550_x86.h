//-------------------------------------------------------------------------------------------------
// File:         q9sc16550_x86.h
//
// Description:  x86 16550 UART SCF driver (module "sc16550", default COM1 at I/O port 0x3F8,
//               IRQ 4 / vector 0x24): static storage layout with 512-byte RX ring buffer and
//               C/assembler declarations. Built as position-independent code without globals.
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

#ifndef Q9SC16550_X86_H
#define Q9SC16550_X86_H

#define Q9U16550_RX_SIZE    512U        // power of two RX ring buffer size
#define Q9U16550_RX_MASK    (Q9U16550_RX_SIZE - 1U)
#define Q9U16550_STATE_SIZE 640U        // static storage size (header data field)

#ifndef __ASSEMBLER__
#include <stdint.h>
#include "q9scfdrv_x86.h"

#pragma GCC visibility push(hidden)

// Driver static storage (offset 0 = Q9_ScfDrvDispatch).
typedef struct {
    Q9_ScfDrvDispatch dispatch;         // filled by mod_entry
    void *isr_entry;                    // runtime address of q9u16550_isr_stub
    uint16_t port;                      // base I/O port (e.g. 0x3F8)
    uint8_t irq;                        // PC IRQ line (4 for COM1, 3 for COM2)
    uint8_t irq_installed;              // 1 if Q$Irq handler is registered
    volatile uint32_t rx_head;          // next write index
    volatile uint32_t rx_tail;          // next read index
    uint8_t rx_buf[Q9U16550_RX_SIZE];   // RX ring buffer
} Q9U16550_State;

uint32_t q9u16550_kcall(void *block);
uint32_t q9u16550_init(void *drv_globals, Q9_DevList *dev);
uint32_t q9u16550_term(void *drv_globals, Q9_DevList *dev);
int32_t  q9u16550_read(void *drv_globals, Q9_DevList *dev);
uint32_t q9u16550_write(void *drv_globals, Q9_DevList *dev, uint8_t ch);
int32_t  q9u16550_ready(void *drv_globals, Q9_DevList *dev);
uint32_t q9u16550_isr(Q9U16550_State *st);

#pragma GCC visibility pop
#endif

#endif
