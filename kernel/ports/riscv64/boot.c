#include "../../core/boot_output.h"
#include <stdint.h>
#include "../../native/boot_info.h"
#include "memory.h"

#define Q9R_RESERVED_END UINT64_C(0x81000000)
#define Q9R_FDT_LIMIT (1024U * 1024U)
#ifndef Q9R_BOOT_MODULE_COUNT
#define Q9R_BOOT_MODULE_COUNT 0
#endif

static struct q9a_boot_info boot_info;
static struct q9a_boot_environment environment;
extern const struct q9a_boot_module q9boot_modules[];

extern unsigned char __q9boot_start[], __q9boot_end[];
extern const unsigned char q9boot_kernel_mod[], q9boot_kernel_mod_end[];

static uint32_t fdt_size(const unsigned char *tree)
{
    return (uint32_t)tree[4] << 24 | (uint32_t)tree[5] << 16 |
           (uint32_t)tree[6] << 8 | tree[7];
}

static int prepare_memory(const void *tree)
{
    if (!tree) return 0;
    const unsigned char *bytes = tree;
    if (fdt_size(bytes) < 40U || fdt_size(bytes) > Q9R_FDT_LIMIT) return 0;
    struct q9_memory_map map;
    if (!q9_memory_parse(tree, fdt_size(bytes), &map) ||
        !q9_memory_exclude(&map, 0, Q9R_RESERVED_END)) return 0;
    q9_boot_memory_init(&environment.memory);
    for (unsigned int i = 0; i < map.count; ++i) {
        uint64_t start = (map.range[i].start + 4095U) & ~UINT64_C(4095);
        uint64_t end = map.range[i].end & ~UINT64_C(4095);
        if (start >= end) continue;
        uint64_t length = end - start;
        if (!q9_boot_memory_add(&environment.memory, start >> 32, start,
                                length >> 32, length,
                                Q9_BOOT_RAM_BYTE | Q9_BOOT_RAM_EXEC,
                                Q9_BOOT_RAM_FREE)) return 0;
    }
    return q9_boot_memory_valid(&environment.memory, UINT32_MAX, UINT32_MAX, 4096U);
}

void q9r_uart_init(void);
void q9r_uart_putc(unsigned char ch);
void q9r_uart_puts(const char *text);

void q9r_boot_main(uint64_t hart_id, const void *firmware_tree)
{
    q9r_uart_init();
    if (hart_id != 0) {
        if (Q9_BOOT_DEBUG) q9r_uart_puts("Q9 RV64: secondary hart parked\n");
        return;
    }
    if (!prepare_memory(firmware_tree)) {
        q9r_uart_puts("Q9 RV64: invalid firmware memory map\n");
        return;
    }
    const size_t kernel_size = (size_t)(q9boot_kernel_mod_end - q9boot_kernel_mod);
    const uintptr_t kernel_address = UINT64_C(0x80300000);
    volatile unsigned char *destination = (volatile unsigned char *)kernel_address;
    for (size_t i = 0; i < kernel_size; ++i) destination[i] = q9boot_kernel_mod[i];

    boot_info.magic = Q9A_BOOT_MAGIC;
    boot_info.count = Q9R_BOOT_MODULE_COUNT;
    boot_info.modules = q9boot_modules;
    boot_info.early_put = q9r_uart_putc;
    environment.magic = Q9A_BOOT_ENV_MAGIC;
    environment.abi = Q9A_BOOT_ENV_ABI;
    environment.size = sizeof(environment);
    environment.loader_start = (uintptr_t)__q9boot_start;
    environment.loader_end = (uintptr_t)__q9boot_end;
    environment.stream_start = 0;
    environment.stream_size = 0;
    environment.module_start = UINT64_C(0x80100000);
    environment.module_size = UINT64_C(0x00100000);
    environment.firmware_context = firmware_tree;
    environment.activate_memory = 0;
    ((void (*)(const struct q9a_boot_info *,
               const struct q9a_boot_environment *))(uintptr_t)(kernel_address + 0x800))
        (&boot_info, &environment);
}
