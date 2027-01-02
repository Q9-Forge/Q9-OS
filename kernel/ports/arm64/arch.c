/* AArch64 implementation of the shared 64-bit kernel CPU boundary. */
#include "../../native/q9k64_arch.h"

int q9k64_cpu_initialize(void)
{
    uint64_t level, cpacr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(level));
    if (level != 4) return 0;
    /* Context switches preserve user FP/SIMD state in context.S. */
    __asm__ volatile("mrs %0, cpacr_el1" : "=r"(cpacr));
    cpacr |= UINT64_C(3) << 20;
    __asm__ volatile("msr cpacr_el1, %0; isb" : : "r"(cpacr) : "memory");
    return 1;
}

int q9k64_user_mode(uint64_t status) { return (status & 15U) == 0; }
int q9k64_is_syscall(uint64_t cause) { return (cause >> 26) == 0x15; }
uint32_t q9k64_fault_code(uint64_t cause) { return (uint32_t)(cause >> 26); }
const char *q9k64_fault_reason(uint32_t code)
{
    switch (code) {
    case 0x00: return "unknown or undefined instruction";
    case 0x07: return "floating-point or SIMD access trap";
    case 0x0e: return "illegal execution state";
    case 0x20: return "instruction abort";
    case 0x22: return "instruction address alignment fault";
    case 0x24: return "data abort";
    case 0x26: return "stack alignment fault";
    case 0x2c: return "floating-point exception";
    case 0x30: return "breakpoint";
    case 0x32: return "single-step exception";
    case 0x34: return "watchpoint";
    case 0x3c: return "breakpoint instruction";
    default: return "unknown exception";
    }
}
uint64_t q9k64_initial_user_status(void) { return UINT64_C(0x340); }

uint64_t q9k64_counter(void)
{ uint64_t value; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(value)); return value; }

uint64_t q9k64_counter_frequency(const void *firmware_tree)
{
    (void)firmware_tree;
    uint64_t value;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
    return value;
}

void q9k64_publish_code(const void *address, size_t size)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line = (size_t)4 << ((ctr >> 16) & 15);
    uintptr_t start = (uintptr_t)address & ~(uintptr_t)(line - 1);
    for (uintptr_t p = start; p < (uintptr_t)address + size; p += line)
        __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish; ic iallu; dsb ish; isb" : : : "memory");
}

void q9k64_set_exception_vector(uintptr_t address)
{ __asm__ volatile("msr vbar_el1, %0; isb" : : "r"(address) : "memory"); }

void q9k64_fault_read(struct q9k64_fault_state *state)
{
    __asm__ volatile("mrs %0, esr_el1" : "=r"(state->cause));
    __asm__ volatile("mrs %0, far_el1" : "=r"(state->address));
    __asm__ volatile("mrs %0, elr_el1" : "=r"(state->pc));
}

void q9k64_idle(void) { __asm__ volatile("wfe"); }
void q9k64_halt(void) { for (;;) __asm__ volatile("wfe"); }

#ifdef Q9A_TEST
void q9k64_test_finish(unsigned int result)
{
    /* AArch64 semihosting SYS_EXIT_EXTENDED, enabled explicitly by the runner. */
    uint64_t block[2] = {0x20026, result};
    register uint64_t operation __asm__("x0") = 0x20;
    register uint64_t argument __asm__("x1") = (uintptr_t)block;
    __asm__ volatile("hlt #0xf000" : "+r"(operation), "+r"(argument) : : "memory");
    for (;;) __asm__ volatile("wfe");
}

#endif
