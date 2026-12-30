// Scratch space above the BIOS bootstrap (0x7c00..0xbbff), below 64 KiB.
#define RAW_MAP 0xc000
#define RAW_END 0xd800
#define MB_MAP  0xe000

#ifndef __ASSEMBLER__
#include <stdint.h>

struct bios_range {
    uint64_t base, length;
    uint32_t type, attributes;
};
struct __attribute__((packed)) mb_range {
    uint32_t size;
    uint64_t base, length;
    uint32_t type;
};
_Static_assert(sizeof(struct bios_range) == 24 && sizeof(struct mb_range) == 24,
               "BIOS and Multiboot record sizes");

unsigned q9_pc_ram_map(const struct bios_range *raw, unsigned count, struct mb_range *out);
unsigned q9_e820_map(const struct bios_range *raw, unsigned count, struct mb_range *out);
#endif
