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

/* Segment selectors of the flat GDT built by Q9X_GdtInit. */
#include "q9x86_sel.h"
#include "q9x86_frame.h"

/* Interrupt vector layout. */
#define Q9X_VEC_IRQ_BASE  0x40U /* IRQ0..15 -> vectors 0x40..0x4F, as on
                                   Q9/x86 (drivers use these numbers) */
#define Q9X_VEC_IRQ_COUNT 16U

#define Q9X_EFLAGS_IF     0x00000200U   /* interrupt enable flag */
#define Q9X_EFLAGS_ID     0x00200000U   /* CPUID available flag */
#define Q9X_EFLAGS_BASE   0x00000002U   /* always-one bit */

/*
 * Register image built by the interrupt stubs (lowest address first).
 * The layout is the 0x40-byte register frame of Q9/x86, so it can
 * be handed to service routines of system modules. The CR0 slot is where PUSHA
 * stores ESP. user_esp/user_ss exist only when the CPU came from ring 3.
 * An exception error code is not part of the frame; the stubs store it
 * in Q9X_TrapErrorCode.
 */
typedef struct Q9X_TrapFrame {
    uint16_t ds, es, fs, gs;
    uint32_t edi, esi, ebp, cr0, ebx, edx, ecx, eax;
    uint32_t vector;
    uint32_t eip;
    uint16_t cs, reserved1;
    uint32_t eflags;
    uint32_t user_esp;
    uint16_t user_ss, reserved2;
#ifdef Q9_ARCH_XTENSA
    uint32_t a0, a9, a10, a11, a12, a13, a14, a15;
    uint32_t sar, lbeg, lend, lcount, ps, threadptr, reserved_xtensa[2];
#endif
} Q9X_TrapFrame;

_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ds) == Q9X_TF_DS, "frame ds");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, gs) == Q9X_TF_GS, "frame gs");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, edi) == Q9X_TF_EDI, "frame edi");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, esi) == Q9X_TF_ESI, "frame esi");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ebp) == Q9X_TF_EBP, "frame ebp");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, cr0) == Q9X_TF_CR0, "frame cr0");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ebx) == Q9X_TF_EBX, "frame ebx");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, edx) == Q9X_TF_EDX, "frame edx");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, ecx) == Q9X_TF_ECX, "frame ecx");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, eax) == Q9X_TF_EAX, "frame eax");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, vector) == Q9X_TF_VECTOR, "frame vector");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, eip) == Q9X_TF_EIP, "frame eip");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, cs) == Q9X_TF_CS, "frame cs");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, eflags) == Q9X_TF_EFLAGS, "frame eflags");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, user_esp) == Q9X_TF_USER_ESP, "frame user_esp");
_Static_assert(__builtin_offsetof(Q9X_TrapFrame, user_ss) == Q9X_TF_USER_SS, "frame user_ss");
_Static_assert(sizeof(Q9X_TrapFrame) == Q9X_TF_SIZE, "frame size");

/* Size of the frame for a same-privilege (ring 0) interrupt. */
#ifdef Q9_ARCH_XTENSA
#define Q9X_TRAPFRAME_KERNEL_SIZE Q9X_TF_SIZE
#else
#define Q9X_TRAPFRAME_KERNEL_SIZE 0x38U
#endif

/* CR0 value recorded in the frame of a new process (PE | ET | NE). */
#define Q9X_CR0_INITIAL   0x00000031U

/* Vector value marking a frame that was not built by an interrupt. */
#define Q9X_FRAME_SYNTHETIC 0xFFFFFFFFU

/* Software interrupt that does nothing but let a pending switch happen. */
#define Q9X_VEC_RESCHED   0x81U

/* Error code of the last exception that pushed one (set by the stubs). */
extern uint32_t Q9X_TrapErrorCode;

/* Trap/interrupt handler; may modify the frame it is given. */
typedef void (*Q9X_TrapHandler)(Q9X_TrapFrame *frame);

/* ---- inline CPU primitives ---------------------------------------------- */

#ifdef Q9_ARCH_XTENSA
#include "../kernel_esp32/cpu.h"
#else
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
#endif

/* ---- q9x86_gdt.c ---------------------------------------------------------- */

/* Build and load the flat GDT and the TSS. */
void Q9X_GdtInit(void);

/* Set the ring 0 stack used when an interrupt arrives in ring 3. */
void Q9X_TssSetKernelStack(uint32_t esp0);

/* ---- q9x86_trap.c --------------------------------------------------------- */

/* Build and load the IDT; all vectors enter Q9X_IsrDispatch. */
void Q9X_TrapInit(void);

/* Install (or with NULL remove) the handler of one vector. */
void Q9X_TrapSetHandler(uint8_t vector, Q9X_TrapHandler handler);

/* Handler of one vector (NULL = default treatment). */
Q9X_TrapHandler Q9X_TrapGetHandler(uint8_t vector);

/* Common C entry of all vectors; returns the frame to resume. */
Q9X_TrapFrame *Q9X_IsrDispatch(Q9X_TrapFrame *frame);

/* Print a register dump and stop the system. */
void Q9X_Panic(const char *message, const Q9X_TrapFrame *frame);

/* ---- q9x86_irq.c ---------------------------------------------------------- */

/* Remap the two 8259 PICs to Q9X_VEC_IRQ_BASE and mask all lines. */
void Q9X_PicInit(void);

/* Enable one IRQ line (0..15). */
void Q9X_PicUnmask(uint8_t irq);

/* Acknowledge an IRQ (0..15). */
void Q9X_PicEoi(uint8_t irq);

/* Program PIT channel 0 as periodic tick source. */
void Q9X_PitInit(uint32_t hz);

/* ---- assembler entry points (q9x86_entry.S, q9x86_isr.S) ------------------ */

/* Load GDTR, reload all segment registers and the task register. */
void Q9X_GdtLoad(const void *gdt_pointer, uint32_t tss_selector);

/* First interrupt stub; stub n is at Q9X_IsrStubs + n * Q9X_ISR_STUB_SIZE. */
extern const uint8_t Q9X_IsrStubs[];
#define Q9X_ISR_STUB_SIZE 16U

/* Return target of processes whose entry function returns (does Q$Exit). */
void Q9X_TaskExitStub(void);

/* ---- q9x86_native.S: calls in the Q9 register conventions ----------- */

/* Call a service routine of a system module: EAX = block, EBX = data, the process
 * and the register frame on the stack. Returns its error code. */
uint32_t Q9X_NativeService(uint32_t routine, uint32_t data, uint8_t *block,
                           void *process, void *frame);

/* Call a system module's entry: EAX = system globals, EBX and the stack
 * argument = the module's static storage. Returns its error code. */
uint32_t Q9X_NativeModuleEntry(uint32_t entry, void *statics, void *globals);

/* Call an interrupt routine installed with Q$Irq: EAX = eax_value, EBX =
 * statics, stack: register frame, vector. Returns EAX (Q9_ERR_NOTME = not mine). */
uint32_t Q9X_NativeIrq(uint32_t entry, uint32_t statics, uint32_t eax_value,
                       void *frame, uint32_t vector);

/* Call a trap handler for a trap call: caller's registers from the frame,
 * EBX = statics; its EAX is stored in the frame. words = trap number
 * (low word) and function number (high word). */
void Q9X_NativeTrap(uint32_t entry, uint32_t statics, void *frame,
                    uint32_t words);

/* Call the init or term routine of a trap handler: EAX = trap number,
 * EBX = statics, two values on the stack. */
void Q9X_NativeTrapSetup(uint32_t routine, uint32_t statics, uint32_t trap,
                         uint32_t first, uint32_t second);

/* System-state service entry published in the system globals: EAX =
 * parameter block, returns the error code in EAX. */
void Q9X_SysCallEntry(void);

/* Hooks published in the system globals: return 0 / return QErr$UnkSvc. */
void Q9X_HookNop(void);
void Q9X_HookUnknown(void);

/* Set the address the system-globals segment (FS:[0]) reports. */
void Q9X_GdtSetSysGlobals(uint32_t address);

#endif /* Q9X86_CPU_H */
