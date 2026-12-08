//-------------------------------------------------------------------------------------------------
// File:         q9x86_trap.c
//
// Description:  Interrupt descriptor table and the kernel's software dispatch table: every vector
//               enters Q9X_IsrDispatch, which calls the registered handler and performs a pending
//               process switch.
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
// 26-11-27| 0.11| Depth 1 inside a service entered through the globals is system state  | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_cpu.h"
#include "q9x86_console.h"
#include "q9x86_irqtab.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"
#include "q9x86_task.h"

#define IDT_ENTRIES   256
#define GATE_INT_DPL0 0x8EU     /* present, ring 0, 32-bit interrupt gate */
#define GATE_INT_DPL3 0xEEU     /* same, callable from ring 3 */
#define VEC_INT3      3U        /* breakpoint instruction */

#ifndef Q9_ARCH_XTENSA
/* One 8-byte interrupt gate. */
typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t zero;
    uint8_t type_attr;
    uint16_t offset_high;
} IdtEntry;

/* Operand of LIDT. */
typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} IdtPointer;

static IdtEntry idt[IDT_ENTRIES];
static IdtPointer idt_pointer;
#endif

/* Software dispatch table, indexed by vector number. */
static Q9X_TrapHandler trap_table[IDT_ENTRIES];

/* Error code of the last exception that pushed one (written by the stubs). */
uint32_t Q9X_TrapErrorCode;

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TrapInit
// Description:  Point all 256 IDT gates at their stubs and load the IDT. Interrupt gates are used
//               throughout, so handlers run with interrupts disabled. Only the system call vector,
//               the trap call vector and INT3 may be raised from ring 3.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TrapInit(void)
{
#ifdef Q9_ARCH_XTENSA
    Q9E_TrapInit();
#else
    uint32_t vector;

    for (vector = 0U; vector < IDT_ENTRIES; ++vector) {
        uint32_t stub = (uint32_t)Q9X_IsrStubs + vector * Q9X_ISR_STUB_SIZE;

        idt[vector].offset_low = (uint16_t)(stub & 0xFFFFU);
        idt[vector].selector = Q9X_SEL_KCODE;
        idt[vector].zero = 0U;
        idt[vector].type_attr =
            (vector == Q9X_SVC_VECTOR || vector == Q9X_TRAP_VECTOR ||
             vector == VEC_INT3)
            ? GATE_INT_DPL3 : GATE_INT_DPL0;
        idt[vector].offset_high = (uint16_t)(stub >> 16);
        trap_table[vector] = 0;
    }
    idt_pointer.limit = (uint16_t)(sizeof(idt) - 1U);
    idt_pointer.base = (uint32_t)idt;
    __asm__ volatile("lidt %0" : : "m"(idt_pointer));
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TrapSetHandler
// Description:  Install or remove the handler of one vector.
// Parameter:    uint8_t vector                   vector number
//               Q9X_TrapHandler handler          handler, NULL restores the default treatment
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TrapSetHandler(uint8_t vector, Q9X_TrapHandler handler)
{
    trap_table[vector] = handler;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TrapGetHandler
// Description:  Handler of one vector (NULL = default treatment).
// Parameter:    uint8_t vector                   interrupt vector
// Return:       Q9X_TrapHandler                  handler or NULL
//-------------------------------------------------------------------------------------------------
Q9X_TrapHandler Q9X_TrapGetHandler(uint8_t vector)
{
    return trap_table[vector];
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IsrDispatch
// Description:  C entry of every interrupt and exception. Unhandled exceptions and software
//               interrupts terminate the running process (or panic when the kernel itself
//               faulted); unhandled IRQs are counted. Process switches: a process in system state
//               (nested dispatch, depth > 1, or depth 1 inside a service entered through the
//               service entry of the globals) is not preempted; it only leaves the CPU when it
//               blocks, which the service entry signals through the reschedule vector. Everything
//               else switches when the outermost dispatch returns. Before the current process
//               resumes its own code, a pending kill or signal is carried out on its own stack.
// Parameter:    Q9X_TrapFrame *frame             saved context of the interrupted code
// Return:       Q9X_TrapFrame *                  The frame to resume: the same one, or that of
//                                                another process when a switch was requested.
//-------------------------------------------------------------------------------------------------
Q9X_TrapFrame *Q9X_IsrDispatch(Q9X_TrapFrame *frame)
{
    uint32_t vector = frame->vector & 0xFFU;
    int is_irq = vector >= Q9X_VEC_IRQ_BASE &&
        vector < Q9X_VEC_IRQ_BASE + Q9X_VEC_IRQ_COUNT;
    int handled;
    int in_service;

    ++Q9X_g.isr_depth;
    if (is_irq)
        ++Q9X_g.irq_depth;
    /* Kernel handler first, then the routines installed with Q$Irq. */
    handled = trap_table[vector] != 0;
    if (handled)
        trap_table[vector](frame);
    if (Q9X_IrqPoll(frame, vector) == Q9X_IRQ_HANDLED)
        handled = 1;
    if (!handled) {
        if (is_irq)
            ++Q9X_g.spurious_irqs;
        else
            Q9X_TaskFault(frame);
    }
#ifdef Q9X_TRACE
    /* Diagnostic build: the first interrupts of every device vector. */
    if (is_irq && vector != Q9X_VEC_IRQ_BASE) {
        /* ... and later ones whenever the outcome changes. */
        static uint8_t seen[Q9X_VEC_IRQ_COUNT];
        static uint8_t last[Q9X_VEC_IRQ_COUNT];
        static uint32_t count[Q9X_VEC_IRQ_COUNT];
        uint32_t line = vector - Q9X_VEC_IRQ_BASE;

        ++count[line];
        if (seen[line] < 3U || last[line] != (uint8_t)handled) {
            if (seen[line] < 3U)
                ++seen[line];
            last[line] = (uint8_t)handled;
            Q9X_KPrintf("Q9X: trace: IRQ %u (vector %x) %s (number %u)\n",
                        line, vector, handled ? "handled" : "not claimed",
                        count[line]);
        }
    }
#endif

    if (is_irq) {
        Q9X_PicEoi((uint8_t)(vector - Q9X_VEC_IRQ_BASE));
        --Q9X_g.irq_depth;
    }

    /* A handler may have asked to resume a different frame (Q$RTE). */
    if (Q9X_g.frame_override != 0) {
        frame = (Q9X_TrapFrame *)Q9X_g.frame_override;
        Q9X_g.frame_override = 0;
    }
    /* Depth 1 is the process's own code, unless it is inside a service it
     * entered through the service entry of the globals (no INT): then it
     * is in system state like a nested dispatch. */
    in_service = Q9X_g.sched.current != NULL &&
        Q9X_g.sched.current->sys_calls != 0U;
    if (Q9X_g.isr_depth == 1U && !in_service)
        Q9X_TaskUserReturn(frame);
    if (Q9X_g.sched.resched != 0U &&
        ((Q9X_g.isr_depth == 1U &&
          (!in_service || Q9X_g.sched.current->state != Q9X_PROC_RUNNING)) ||
         vector == Q9X_VEC_RESCHED))
        frame = Q9X_TaskSwitch(frame);
    --Q9X_g.isr_depth;
    return frame;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_Panic
// Description:  Fatal kernel error: print the message and (if given) the register image, then stop
//               the system.
// Parameter:    const char *message              reason
//               const Q9X_TrapFrame *frame       trap frame or NULL
// Return:       void                             Never.
//-------------------------------------------------------------------------------------------------
void Q9X_Panic(const char *message, const Q9X_TrapFrame *frame)
{
    Q9X_IrqDisable();
    Q9X_KPrintf("\nQ9X: PANIC: %s\n", message);
    if (frame != 0) {
        Q9X_KPrintf("  vector=%u error=%08x eip=%08x cs=%04x eflags=%08x\n",
                    frame->vector, Q9X_TrapErrorCode, frame->eip,
                    (uint32_t)frame->cs, frame->eflags);
        Q9X_KPrintf("  eax=%08x ebx=%08x ecx=%08x edx=%08x\n",
                    frame->eax, frame->ebx, frame->ecx, frame->edx);
        Q9X_KPrintf("  esi=%08x edi=%08x ebp=%08x frame=%08x\n",
                    frame->esi, frame->edi, frame->ebp, (uint32_t)frame);
    }
    Q9X_Shutdown(1);
}
