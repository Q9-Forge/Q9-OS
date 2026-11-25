//-------------------------------------------------------------------------------------------------
// File:         q9x86_irq.c
//
// Description:  PC interrupt hardware: 8259 PIC pair (remap, mask, EOI) and 8254 PIT channel 0 as
//               the system tick source.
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

#include "q9x86_cpu.h"

#define PIC1_CMD   0x20U
#define PIC1_DATA  0x21U
#define PIC2_CMD   0xA0U
#define PIC2_DATA  0xA1U
#define PIC_EOI    0x20U

#define PIT_CH0    0x40U
#define PIT_MODE   0x43U
#define PIT_HZ     1193182U     /* PIT input clock */

#define POST_PORT     0x80U   /* unused diagnostic port, written for a short delay */
#define ICW1_INIT     0x11U   /* ICW1: initialization, ICW4 follows */
#define ICW3_MASTER   0x04U   /* ICW3 master: slave on IRQ2 (bit mask) */
#define ICW3_SLAVE    0x02U   /* ICW3 slave: its cascade number */
#define ICW4_8086     0x01U   /* ICW4: 8086 mode */
#define PIC_MASK_ALL  0xFFU   /* mask register: all lines off */
#define PIC_LINES     8U      /* lines per PIC */
#define PIT_CH0_SQUARE 0x36U  /* channel 0, low then high byte, mode 3 (square wave) */

//-------------------------------------------------------------------------------------------------
// Function:     io_wait
// Description:  Short delay for old PICs: write to the unused POST port.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void io_wait(void)
{
    Q9X_Out8(POST_PORT, 0U);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PicInit
// Description:  Initialize both PICs: IRQ0-7 -> vectors Q9X_VEC_IRQ_BASE + 0..7,
//               IRQ8-15 -> Q9X_VEC_IRQ_BASE + 8..15, 8086 mode, all lines masked.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_PicInit(void)
{
    Q9X_Out8(PIC1_CMD, ICW1_INIT);                  /* ICW1: init, expect ICW4 */
    io_wait();
    Q9X_Out8(PIC2_CMD, ICW1_INIT);
    io_wait();
    Q9X_Out8(PIC1_DATA, Q9X_VEC_IRQ_BASE);      /* ICW2: vector offsets */
    io_wait();
    Q9X_Out8(PIC2_DATA, Q9X_VEC_IRQ_BASE + PIC_LINES);
    io_wait();
    Q9X_Out8(PIC1_DATA, ICW3_MASTER);                 /* ICW3: slave on IRQ2 */
    io_wait();
    Q9X_Out8(PIC2_DATA, ICW3_SLAVE);
    io_wait();
    Q9X_Out8(PIC1_DATA, ICW4_8086);                 /* ICW4: 8086 mode */
    io_wait();
    Q9X_Out8(PIC2_DATA, ICW4_8086);
    io_wait();
    Q9X_Out8(PIC1_DATA, PIC_MASK_ALL);                 /* mask everything */
    Q9X_Out8(PIC2_DATA, PIC_MASK_ALL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PicUnmask
// Description:  Enable one IRQ line; lines 8-15 also open the cascade (IRQ2).
// Parameter:    uint8_t irq                      IRQ number 0..15
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_PicUnmask(uint8_t irq)
{
    if (irq >= 8U) {
        Q9X_Out8(PIC2_DATA, (uint8_t)(Q9X_In8(PIC2_DATA) & ~(1U << (irq - 8U))));
        irq = 2U;
    }
    Q9X_Out8(PIC1_DATA, (uint8_t)(Q9X_In8(PIC1_DATA) & ~(1U << irq)));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PicEoi
// Description:  Send end-of-interrupt for an IRQ (to both PICs for lines 8-15).
// Parameter:    uint8_t irq                      IRQ number 0..15
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_PicEoi(uint8_t irq)
{
    if (irq >= 8U)
        Q9X_Out8(PIC2_CMD, PIC_EOI);
    Q9X_Out8(PIC1_CMD, PIC_EOI);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PitInit
// Description:  Program PIT channel 0 as a square-wave generator on IRQ0.
// Parameter:    uint32_t hz                      tick frequency (19..1193182)
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_PitInit(uint32_t hz)
{
    uint32_t divisor = PIT_HZ / hz;

    Q9X_Out8(PIT_MODE, PIT_CH0_SQUARE);                  /* ch 0, lo/hi, mode 3 */
    Q9X_Out8(PIT_CH0, (uint8_t)(divisor & 0xFFU));
    Q9X_Out8(PIT_CH0, (uint8_t)((divisor >> 8) & 0xFFU));
}
