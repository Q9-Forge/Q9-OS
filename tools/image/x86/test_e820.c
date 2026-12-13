// Host tests for the real-mode firmware map conversion.
#include "e820.h"
#include <assert.h>
#include <stdio.h>

#define M 0x100000ULL

int main(void)
{
    struct mb_range out[64];
    struct bios_range map[] = {
        { 128*M, 64*M, 1, 1 },
        { 0, 64*M, 1, 1 },
        { 24*M, 16*M, 1, 1 },
        { 32*M, M, 2, 1 },
        { 16*M, M, 2, 0 },  // disabled entry
        { 64*M, 64*M, 1, 1 },
        { 140*M, M, 1, 3 }, // nonvolatile
        { 0x100000000ULL, 2*M, 1, 1 },
        { 40*M, 0, 2, 1 },
        { 0xff000000, UINT64_MAX, 1, 1 },
    };
    unsigned n = sizeof(map)/sizeof(map[0]);
    assert(q9_e820_map(map, n, out) == 4 * sizeof(*out));
    assert(out[0].base == M && out[0].length == 31*M);
    assert(out[1].base == 33*M && out[1].length == 107*M);
    assert(out[2].base == 141*M && out[2].length == 51*M);
    assert(out[3].base == 0xff000000 && out[3].length == 0xfff000);
    for (unsigned i = 0; i < 4; ++i)
        assert(out[i].size == 20 && out[i].type == 1);
    map[3].base = 3*M;  // reserved hole in boot area
    assert(!q9_e820_map(map, n, out));
    assert(!q9_e820_map(map, 0, out));
    assert(!q9_e820_map(map, 257, out));
    struct bios_range many[65] = {{ M, 15*M, 1, 1 }};
    for (unsigned i = 1; i < 65; ++i)
        many[i] = (struct bios_range){ (16 + i*2)*M, M, 1, 1 };
    assert(q9_e820_map(many, 64, out) == sizeof(out));
    assert(!q9_e820_map(many, 65, out));
    puts("PASS E820 ordering, reservations, gaps, clipping, staging and capacity");
}
