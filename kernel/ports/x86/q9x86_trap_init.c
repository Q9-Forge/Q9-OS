//-------------------------------------------------------------------------------------------------
// File:         q9x86_trap_init.c
//
// Description:  x86 IDT setup. Shared trap registration and dispatch live in kernel/paramblock.
//-------------------------------------------------------------------------------------------------
#include "q9x86_cpu.h"
#include "q9x86_svcnum.h"

#define IDT_ENTRIES   256U
#define GATE_INT_DPL0 0x8EU
#define GATE_INT_DPL3 0xEEU
#define VEC_INT3      3U

typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t zero;
    uint8_t type_attr;
    uint16_t offset_high;
} IdtEntry;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} IdtPointer;

static IdtEntry idt[IDT_ENTRIES];
static IdtPointer idt_pointer;

void Q9X_PortTrapInit(void)
{
    uint32_t vector;
    for (vector = 0U; vector < IDT_ENTRIES; ++vector) {
        uint32_t stub = (uint32_t)Q9X_IsrStubs + vector * Q9X_ISR_STUB_SIZE;
        idt[vector].offset_low = (uint16_t)(stub & 0xFFFFU);
        idt[vector].selector = Q9X_SEL_KCODE;
        idt[vector].zero = 0U;
        idt[vector].type_attr =
            (vector == Q9X_SVC_VECTOR || vector == Q9X_TRAP_VECTOR ||
             vector == VEC_INT3) ? GATE_INT_DPL3 : GATE_INT_DPL0;
        idt[vector].offset_high = (uint16_t)(stub >> 16);
    }
    idt_pointer.limit = (uint16_t)(sizeof(idt) - 1U);
    idt_pointer.base = (uint32_t)idt;
    __asm__ volatile("lidt %0" : : "m"(idt_pointer));
}
