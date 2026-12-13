#include <assert.h>
#include <stdio.h>
#include "../core/boot_memory.h"
int main(void)
{
    struct q9_boot_memory m;
    q9_boot_memory_init(&m);
    assert(!q9_boot_memory_valid(&m,0,0xfffffff0UL,16));
    assert(q9_boot_memory_add(&m,0,0x1000,0,0x2000,Q9_BOOT_RAM_BYTE,0));
    assert(q9_boot_memory_valid(&m,0,0xfffffff0UL,16));
    assert(q9_boot_memory_add(&m,1,0,0,0x1000,Q9_BOOT_RAM_BYTE,0));
    assert(!q9_boot_memory_valid(&m,0,0xfffffff0UL,16));
    assert(q9_boot_memory_valid(&m,2,0,16));
    q9_boot_put32(m.bytes+16+24,0);q9_boot_put32(m.bytes+20+24,0x2000);
    assert(!q9_boot_memory_valid(&m,2,0,16)); /* overlap */
    q9_boot_put32(m.bytes+20+24,0x3000);
    assert(q9_boot_memory_valid(&m,2,0,16)); /* adjacency */
    m.bytes[5]=2;assert(!q9_boot_memory_valid(&m,2,0,16));m.bytes[5]=1;
    m.bytes[7]=23;assert(!q9_boot_memory_valid(&m,2,0,16));m.bytes[7]=24;
    q9_boot_put32(m.bytes+8,65);assert(!q9_boot_memory_valid(&m,2,0,16));
    q9_boot_memory_init(&m);
    q9_boot_memory_add(&m,0xffffffffUL,0xfffffff0UL,0,32,Q9_BOOT_RAM_BYTE,0);
    assert(!q9_boot_memory_valid(&m,0xffffffffUL,0xffffffffUL,16)); /* wrap */
    q9_boot_memory_init(&m);
    q9_boot_memory_add(&m,0,0x1001,0,16,Q9_BOOT_RAM_BYTE,0);
    assert(!q9_boot_memory_valid(&m,0,0xfffffff0UL,16));
    q9_boot_memory_init(&m);
    q9_boot_memory_add(&m,0,0x1000,0,16,8,0);
    assert(!q9_boot_memory_valid(&m,0,0xfffffff0UL,16));
    puts("PASS common loader RAM map: widths, overlap, bounds, overflow, version and alignment");
    return 0;
}
