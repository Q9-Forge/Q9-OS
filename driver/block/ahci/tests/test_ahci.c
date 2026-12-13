/* Host simulation with independent CPU and bus addresses. */
#include <assert.h>
#include <string.h>
#include "../common/ahci.h"
#include "q9driver.h"

struct mock {
    uint32_t regs[128];
    uint8_t dma[AHCI_BYTES];
    unsigned commands, stuck, extended, syncs;
};

static uint32_t rd(void *ctx, unsigned reg)
{
    return ((struct mock *)ctx)->regs[reg/4];
}

static void wr(void *ctx, unsigned reg, uint32_t value)
{
    struct mock *m = ctx;
    uint8_t *h = m->dma, *f = h+1280, *data = h+4096;
    m->regs[reg/4] = reg == 0x110 || reg == 0x130 ? 0 : value;
    if (reg != 0x138) return;
    ++m->commands;
    if (f[2]==0xea) {
        assert(h[0]==5 && !h[2]);
        m->regs[reg/4]=0;
        return;
    }
    if (f[2]==0x35) {
        assert(h[0]==0x45 && h[2]==1 && f[12]==1 && f[9]==1);
        assert(f[4]==6 || f[4]==7);
        assert(f[140]==255 && f[141]==1 && data[511]==42);
        h[5]=2;
        m->regs[reg/4]=0;
        return;
    }
    assert(value == 1 && h[0] == 5 && h[2] == 1 && f[0] == 0x27 && f[1] == 0x80);
    assert(h[12] == 1 && f[132] == 1 && rd(ctx, 0x104) == 1);
    if (m->stuck) return;
    if (f[2] == 0xec) {
        memset(data, 0, 512);
        data[99] = 3;
        data[54] = '9';
        data[55] = 'Q';
        if (m->extended) {
            data[167] = 0x44;
            data[205] = 1;
            data[213] = 0x50;
            data[235] = 8;
        } else data[123] = 3;
        h[5] = 2;
    } else {
        assert(f[12] == 1 && f[4] == 7);
        if (m->extended) {
            assert(f[2] == 0x25 && f[9] == 1 && f[141] == 15);
            h[5] = 16;
        } else {
            assert(f[2] == 0xc8 && f[7] == 0x42 && f[141] == 1);
            h[5] = 2;
        }
        memset(data, 42, h[5]*256U);
    }
    m->regs[reg/4] = 0;
}

static void sync_dma(void *ctx, void *addr, int send)
{
    struct mock *m = ctx;
    assert(addr == m->dma && (send == 0 || send == 1));
    ++m->syncs;
}

static void delay(void *ctx, unsigned us)
{
    (void)ctx;
    assert(us);
}

int main(void)
{
    for (unsigned ext = 0; ext < 2; ++ext) {
        struct mock m = {.extended = ext};
        struct ahci d = {.host = {&m,rd,wr,sync_dma,delay,m.dma,UINT64_C(0x100000000)}};
        assert(ahci_start(&d) == AHCI_ABSENT);
        wr(&m, 12, 1);
        wr(&m, 0x128, 0x103);
        assert(ahci_start(&d) == AHCI_FAILED);
        wr(&m, 0, 0x80000000);
        wr(&m, 0x100, 0x4000);
        wr(&m, 0x124, 0xeb140101);
        assert(ahci_start(&d) == AHCI_ABSENT && !m.commands);
        wr(&m, 0x124, 0x101);
        assert(!ahci_driver(&d,Q9D_START,0,0));
        assert(!strcmp(d.media.model,"Q9"));
        struct q9a_block_info info;
        assert(!ahci_driver(&d,Q9D_BLOCK_INFO,(uintptr_t)&info,sizeof(info)));
        assert(info.read_only && info.sector_size == (ext ? 4096 : 512));
        uint8_t data[4096] = {0};
        struct q9a_block_read r = {ext ? UINT64_C(0x100000007) : 0x2000007, data};
        assert(ahci_driver(&d,Q9D_BLOCK_WRITE,(uintptr_t)&r,sizeof(r)) < 0);
        assert(ahci_read(&d,info.sectors,data) && m.commands == 1);
        assert(!ahci_driver(&d,Q9D_BLOCK_READ,(uintptr_t)&r,sizeof(r)));
        assert(data[info.sector_size-1] == 42 && m.syncs >= 5);
        if (ext) {
            d.media.sector_size=512;
            d.slice.start=UINT64_C(0x100000006);
            d.slice.count=2;
            unsigned before=m.commands;
            r.sector=2;
            assert(ahci_driver(&d,Q9D_BLOCK_WRITE,(uintptr_t)&r,sizeof(r))<0);
            r.sector=UINT64_MAX;
            assert(ahci_driver(&d,Q9D_BLOCK_WRITE,(uintptr_t)&r,sizeof(r))<0);
            assert(ahci_driver(&d,Q9D_BLOCK_READ,(uintptr_t)&r,sizeof(r))<0);
            assert(m.commands==before);
            for (r.sector=0;r.sector<2;r.sector++)
                assert(!ahci_driver(&d,Q9D_BLOCK_WRITE,(uintptr_t)&r,sizeof(r)));
            assert(!ahci_driver(&d,Q9D_BLOCK_SYNC,0,0));
            assert(m.commands==before+3);
        }
        m.stuck = 1;
        assert(ahci_read(&d,0,data) && !d.ready);
        assert(!ahci_stop(&d) && rd(&m,0x100) == 0x4000);
    }
}
