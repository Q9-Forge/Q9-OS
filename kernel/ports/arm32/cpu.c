#include "q9_port.h"
#include "q9k_string.h"

/* The shared 32-bit ABI uses eax and ebx as the first two arguments. */
Q9X_TrapFrame *arm_dispatch(Q9X_TrapFrame *f, uint32_t vector)
{
    extern int zero_usb_interrupt(void);
    if (vector == 0x40 && zero_usb_interrupt()) return f;
    memset(f, 0, offsetof(Q9X_TrapFrame, r));
    f->eax = f->r[0];
    f->ebx = f->r[1];
    f->eip = f->pc;
    f->user_esp = (uintptr_t)(f + 1);
    f->cs = (f->cpsr & 31) == 0x10 ? Q9X_SEL_UCODE : Q9X_SEL_KCODE;
    f->eflags = Q9X_EFLAGS_BASE | ((f->cpsr & 128) ? 0 : Q9X_EFLAGS_IF);
    f->vector = vector;
    f = Q9X_IsrDispatch(f);
    f->r[0] = f->eax;
    f->r[1] = f->ebx;
    f->pc = f->eip;
    /* SYS and USR share sp. Move a new user context from its launch
     * frame on the kernel stack to the process stack for the first RFE. */
    if ((f->cs & 3) && f->user_esp != (uintptr_t)(f+1)) {
        Q9X_TrapFrame *target = (Q9X_TrapFrame *)(f->user_esp & ~7U) - 1;
        memcpy(target,f,sizeof *f);
        f=target;
    }
    return f;
}

/* Flat system-mode address space. No segment or task-state descriptors. */
void Q9X_GdtInit(void) {}
void Q9X_GdtSetSysGlobals(uint32_t address) { (void)address; }
void Q9X_TssSetKernelStack(uint32_t address) { (void)address; }
