// Convert the firmware map to sorted, nonoverlapping Multiboot RAM ranges.
// A reserved entry always overrides overlapping RAM, regardless of order.
#include "e820.h"
#include "../../../kernel/kernel_common/boot_memory.h"

#define LOW 0x100000U
#define HIGH 0xfffff000U  // exclusive end representable by the 32-bit loader

unsigned q9_e820_map(const struct bios_range *raw, unsigned count, struct mb_range *out)
{
    if (!count || count > (RAW_END - RAW_MAP) / sizeof(*raw))
        return 0;
    unsigned used = 0;
    uint32_t pos = LOW;
    // Walk successive map boundaries without using a large real-mode stack.
    while (pos < HIGH) {
        uint32_t next = HIGH;
        unsigned ram = 0, reserved = 0;
        for (unsigned i = 0; i < count; ++i) {
            const struct bios_range *r = &raw[i];
            if (!(r->attributes & 1) || !r->length || r->base >= HIGH)
                continue;
            uint32_t start = (uint32_t)r->base;
            uint32_t end = r->length >= HIGH - start ? HIGH : start + (uint32_t)r->length;
            if (end <= pos) continue;
            if (start > pos) {
                if (start < next) next = start;
                continue;
            }
            if (end < next) next = end;
            if (r->type == 1 && !(r->attributes & 2)) ram = 1;
            else reserved = 1;
        }
        if (ram && !reserved) {
            if (used && out[used-1].base + out[used-1].length == pos) {
                out[used-1].length += next - pos;
            } else {
                if (used == Q9_BOOT_MEMORY_MAX) return 0;
                out[used].size = 20;
                out[used].base = pos;
                out[used].length = next - pos;
                out[used].type = 1;
                ++used;
            }
        }
        pos = next;
    }
    // Require the original low-memory staging area before any BIOS copies.
    if (!used || out[0].base != LOW || out[0].length < 0xf00000U) return 0;
    return used * sizeof(*out);
}
