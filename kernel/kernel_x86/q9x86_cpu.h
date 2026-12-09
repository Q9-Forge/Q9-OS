//-------------------------------------------------------------------------------------------------
// File:         q9x86_cpu.h
//
// Description:  x86 CPU interface: port I/O, interrupt flag control, segment selectors, trap
//               frame, GDT/IDT/PIC/PIT services.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Register frame offsets by name (q9x86_frame.h)                           | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_CPU_H
#define Q9X86_CPU_H

#include <stdint.h>

#include "../kernel_common/q9x86_port_api.h"

/* ---- inline CPU primitives ---------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_Out8
// Description:  Write one byte to an I/O port.
// Parameter:    uint16_t port                    I/O port
//               uint8_t value                    value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static inline void Q9X_Out8(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_In8
// Description:  Read one byte from an I/O port.
// Parameter:    uint16_t port                    I/O port
// Return:       uint8_t                          byte read from the port
//-------------------------------------------------------------------------------------------------
static inline uint8_t Q9X_In8(uint16_t port)
{
    uint8_t value;

    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqSave
// Description:  Disable maskable interrupts and return the previous EFLAGS.
// Parameter:    void                             no parameter
// Return:       uint32_t                         previous EFLAGS
//-------------------------------------------------------------------------------------------------
static inline uint32_t Q9X_IrqSave(void)
{
    uint32_t flags;

    __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqRestore
// Description:  Restore the interrupt flag saved by Q9X_IrqSave.
// Parameter:    uint32_t flags                   EFLAGS from Q9X_IrqSave
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static inline void Q9X_IrqRestore(uint32_t flags)
{
    if ((flags & Q9X_EFLAGS_IF) != 0U)
        __asm__ volatile("sti");
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqDisable
// Description:  Disable maskable interrupts.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static inline void Q9X_IrqDisable(void)
{
    __asm__ volatile("cli");
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqWait
// Description:  Enable interrupts and halt until the next one (atomic sti; hlt).
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static inline void Q9X_IrqWait(void)
{
    __asm__ volatile("sti; hlt");
}

static inline void Q9X_CpuReschedule(void)
{ __asm__ volatile("int $0x81" ::: "memory"); }
static inline void Q9X_CpuWaitLocked(void)
{ __asm__ volatile("sti; hlt; cli" ::: "memory"); }
#define Q9X_TRAPFRAME_KERNEL_SIZE 0x38U
#define Q9X_ARCH_SVC_VECTOR 0xFFU
static inline int Q9X_NativeReadable(uint32_t address, uint32_t size)
{ (void)address; (void)size; return 0; }
static inline void Q9X_FilterServices(void) {}
static inline void Q9X_PortInitializeFrame(Q9X_TrapFrame *frame,
                                            uint32_t entry,
                                            uint32_t stack_pointer,
                                            uint32_t os_globals,
                                            int user_state)
{
    (void)os_globals;
    frame->eip = entry;
    if (user_state)
        frame->user_esp = stack_pointer;
}
static inline uint32_t Q9X_PortPrepareKernelStack(uint32_t stack_top,
                                                  uint32_t argument,
                                                  uint32_t exit_stub,
                                                  uint32_t *initial_eax)
{
    uint32_t *stack = (uint32_t *)stack_top;
    *--stack = argument;
    *--stack = exit_stub;
    *initial_eax = 0U;
    return (uint32_t)stack;
}
static inline void Q9X_PortSetKernelReturn(Q9X_TrapFrame *frame,
                                           uint32_t exit_stub)
{ (void)frame; (void)exit_stub; }
static inline int Q9X_PortLoadNative(uint8_t *memory, uint32_t size,
                                      uint32_t granted, void *first_out,
                                      uint32_t *error)
{ (void)memory; (void)size; (void)granted; (void)first_out; (void)error; return 0; }
static inline void Q9X_PortReleaseNative(uint8_t *group)
{ (void)group; }

/* x86-only trap and assembler entry points. */
void Q9X_PortTrapInit(void);
/* ---- assembler entry points (q9x86_entry.S, q9x86_isr.S) ------------------ */

/* Load GDTR, reload all segment registers and the task register. */
void Q9X_GdtLoad(const void *gdt_pointer, uint32_t tss_selector);

/* First interrupt stub; stub n is at Q9X_IsrStubs + n * Q9X_ISR_STUB_SIZE. */
extern const uint8_t Q9X_IsrStubs[];
#define Q9X_ISR_STUB_SIZE 16U

#endif /* Q9X86_CPU_H */
