/* Q9 ARM64 cold start, UART and allocator bring-up; then enter the process runtime. */
#include <stdint.h>
#include "boot_info.h"
#include "q9x86_arena.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"

#define UART_DR (*(volatile uint32_t *)(uintptr_t)0x09000000)
#define UART_FR (*(volatile uint32_t *)(uintptr_t)0x09000018)
#define CPACR_FPEN_NO_TRAP (UINT64_C(3) << 20)   /* CPACR_EL1.FPEN: no FP/SIMD traps at EL0/EL1 */
/* Allocator region defined in kernel.ld (16 MiB above the kernel window). */
extern unsigned char __q9a_heap_start[], __q9a_heap_end[];

void q9a_puts(const char *text)
{
    while (*text) {
        while (UART_FR & (1U << 5)) { }
        UART_DR = (unsigned char)*text++;
    }
}

#ifdef Q9A_TEST
static void finish(unsigned int result)
{
    /* AArch64 semihosting SYS_EXIT_EXTENDED, enabled explicitly by the runner. */
    uint64_t block[2] = {0x20026, result};
    register uint64_t operation __asm__("x0") = 0x20;
    register uint64_t argument __asm__("x1") = (uintptr_t)block;
    __asm__ volatile("hlt #0xf000" : "+r"(operation), "+r"(argument) : : "memory");
    for (;;) __asm__ volatile("wfe");
}

#endif

int q9a_getchar(void)
{
    return (UART_FR & (1U << 4)) ? -1 : (int)(UART_DR & 255U);
}

void q9a_power(uint64_t operation)
{
    register uint64_t function __asm__("x0") = operation;
    __asm__ volatile("hvc #0" : "+r"(function) : : "x1", "x2", "x3", "memory");
}

extern void q9a_enable_identity_mmu(void *, size_t);
extern void q9a_start_runtime(Q9X_Arena *, uint64_t, uint64_t, const struct q9a_boot_info *);

void q9a_main(const struct q9a_boot_info *boot_info)
{
    (void)boot_info;
    static Q9X_Arena arena;
    void *first = 0, *second = 0;
    size_t a = 1, b = 4097;
    uint64_t level, start, now, frequency, cpacr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(level));
    unsigned char *heap = __q9a_heap_start;
    size_t heap_size = (size_t)(__q9a_heap_end - __q9a_heap_start);
    if (level != 4 || sizeof(void *) != 8) goto fail;
    q9a_enable_identity_mmu(heap, heap_size);
    /* Let EL0 programs use FP/SIMD (double, float); context.S keeps that state per process. */
    __asm__ volatile("mrs %0, cpacr_el1" : "=r"(cpacr));
    cpacr |= CPACR_FPEN_NO_TRAP;
    __asm__ volatile("msr cpacr_el1, %0; isb" : : "r"(cpacr) : "memory");
    /* The region is plain RAM, not loader-cleared BSS: start from zero as before. */
    memset(heap, 0, heap_size);
    Q9X_ArenaInit(&arena);
    if (Q9X_ArenaAddRegion(&arena, heap, heap_size) != Q9_ERR_OK) goto fail;
    if (Q9X_ArenaAlloc(&arena, &a, &first) != Q9_ERR_OK || a != 16) goto fail;
    if (Q9X_ArenaAlloc(&arena, &b, &second) != Q9_ERR_OK || b != 4112) goto fail;
    if (first == second || ((uintptr_t)first & 15) || ((uintptr_t)second & 15)) goto fail;
    *(volatile uint64_t *)first = UINT64_C(0x123456789abcdef0);
    *(volatile uint64_t *)second = UINT64_C(0xfedcba9876543210);
    if (*(volatile uint64_t *)first != UINT64_C(0x123456789abcdef0)) goto fail;
    if (Q9X_ArenaFree(&arena, first, a) != Q9_ERR_OK) goto fail;
    if (Q9X_ArenaFree(&arena, second, b) != Q9_ERR_OK) goto fail;
    if (arena.free_size != heap_size || Q9X_ArenaLargestFree(&arena) != heap_size) goto fail;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(start));
    if (frequency == 0) goto fail;
    do { __asm__ volatile("mrs %0, cntpct_el0" : "=r"(now)); } while (now == start);
#ifdef Q9A_TEST
    q9a_puts("Q9 ARM64: BOOTSTRAP PASS\r\n");
    finish(0);
#else
    q9a_start_runtime(&arena, start, frequency, boot_info);
#endif
fail:
    q9a_puts("Q9 ARM64: BOOTSTRAP FAIL\r\n");
#ifdef Q9A_TEST
    finish(1);
#else
    for (;;) __asm__ volatile("wfe");
#endif
}
