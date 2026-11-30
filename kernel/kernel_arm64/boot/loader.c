/* Minimal QEMU virt loader: validate, copy and enter a fixed-address Q9 kernel. */
#include <stdint.h>
#include <stddef.h>
#include "../boot_info.h"
#include "../abi.h"
#include "../module_format.h"
extern const uint64_t q9boot_kernel_profile[2];
extern const struct q9a_boot_info q9a_boot_info;
extern const uint8_t q9boot_kernel[], q9boot_kernel_end[];
#define KERNEL_ADDRESS UINT64_C(0x40200000)
#define RAM_END UINT64_C(0x48000000)

static void put(const char *s)
{
    volatile uint32_t *data = (void *)(uintptr_t)0x09000000;
    volatile uint32_t *flags = (void *)(uintptr_t)0x09000018;
    while (*s) {
        while (*flags & (1U << 5)) { }
        *data = (uint8_t)*s++;
    }
}
static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void fail(void) __attribute__((noreturn));
static void fail(void)
{
    put("Q9 boot: invalid kernel system module\r\n");
    for (;;) __asm__ volatile("wfe");
}
void q9boot_main(void)
{
    const uint8_t *m = q9boot_kernel;
    size_t available = (size_t)(q9boot_kernel_end - m);
    if (!q9a_module_integrity(m, available) || q9boot_kernel_profile[0] != Q9A_ABI_REV) fail();
    uint32_t size = read32(m + 4), entry = read32(m + 0x24), name = read32(m + 0xc);
    uint32_t bss = read32(m + 0x2c), stack = read32(m + 0x30);
    uint64_t address = q9boot_kernel_profile[1];
    if (size != available || address != KERNEL_ADDRESS || size > 0x100000 ||
        entry < 0x58 || entry >= size - 4 || (entry & 3) ||
        name < 0x58 || name >= size - 4 || bss > 0x800000 || stack != 0x10000 ||
        size + (uint64_t)bss + stack > RAM_END - address ||
        m[0x12] != 1 || m[0x13] != 12 || !(m[0x15] & 0x20) ||
        read32(m + 0x34) || read32(m + 0x38)) fail();
    const char expected[] = "kernel";
    if (sizeof(expected) > size - 4 - name) fail();
    for (unsigned int i = 0; i < sizeof(expected); i++) if (m[name + i] != expected[i]) fail();
    uint8_t *destination = (void *)(uintptr_t)address;
    for (size_t i = 0; i < size; i++) destination[i] = m[i];
    for (size_t i = size; i < size + (size_t)bss + stack; i++) destination[i] = 0;
    /* Publish copied instructions before branching to the module entry. */
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line_size = (size_t)4 << ((ctr >> 16) & 15);
    for (uintptr_t p = address; p < address + size; p += line_size)
        __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish; ic iallu; dsb ish; isb" : : : "memory");
    ((void (*)(const struct q9a_boot_info *))(uintptr_t)(address + entry))(&q9a_boot_info);
    fail();
}
