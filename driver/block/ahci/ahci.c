/* Polling, single-slot, partition-protected SATA block device. */
#include "ahci.h"
#include "q9driver.h"

enum { CAP=0, GHC=4, PI=12, CAP2=36, BOHC=40,
       CLB=0, FB=8, IS=16, IE=20, CMD=24, TFD=32, SIG=36,
       SSTS=40, SERR=48, SACT=52, CI=56,
       ST=1, FRE=16, FR=1<<14, CR=1<<15,
       FIS=1024, TABLE=1280, DATA=4096 };

static uint32_t get(struct ahci *d, unsigned reg)
{
    return d->host.read(d->host.context, reg);
}

static void put(struct ahci *d, unsigned reg, uint32_t value)
{
    d->host.write(d->host.context, reg, value);
}

static unsigned port(struct ahci *d)
{
    return 256 + d->unit * 128;
}

static int wait_clear(struct ahci *d, unsigned reg, uint32_t mask)
{
    for (unsigned i = 0; i < 200000; ++i) {
        if (!(get(d, reg) & mask)) return 0;
        d->host.delay_us(d->host.context, 10);
    }
    return AHCI_FAILED;
}

static int halt(struct ahci *d)
{
    unsigned cmd = port(d) + CMD;
    put(d, cmd, get(d, cmd) & ~ST);
    if (wait_clear(d, cmd, CR)) return AHCI_FAILED;
    put(d, cmd, get(d, cmd) & ~FRE);
    return wait_clear(d, cmd, FR);
}

int ahci_stop(struct ahci *d)
{
    unsigned p = port(d);
    d->ready = 0;
    d->slice.count = 0;
    if (!d->active) return 0;
    if (halt(d)) return AHCI_FAILED;
    d->host.sync(d->host.context, d->host.memory, 0);
    for (unsigned i = 0; i < 4; ++i) put(d, p + 4*i, d->saved[i]);
    put(d, p + IS, UINT32_MAX);
    put(d, p + CMD, d->command & ~ST);
    if (d->command & ST) put(d, p + CMD, d->command);
    put(d, p + IE, d->interrupts);
    d->active = 0;
    return 0;
}

static uint32_t le32(const uint8_t *s)
{
    return s[0] | s[1]<<8 | s[2]<<16 | (uint32_t)s[3]<<24;
}

static void store(uint8_t *s, uint64_t value, unsigned bytes)
{
    while (bytes--) {
        *s++ = (uint8_t)value;
        value >>= 8;
    }
}

enum command { READ, IDENTIFY, WRITE, FLUSH
#ifdef Q9_INSTALL_MEDIA
    , BOOT_SWITCH
#endif
};
static int transfer(struct ahci *d, enum command op, uint64_t lba)
{
    unsigned p = port(d), n = op == IDENTIFY ? 512 : op == FLUSH ? 0 : d->media.sector_size;
    if (op == WRITE && (!d->extended || lba < d->slice.start ||
        lba-d->slice.start >= d->slice.count || lba >= d->media.sectors)) return AHCI_FAILED;
#ifdef Q9_INSTALL_MEDIA
    if (op == BOOT_SWITCH) {
        if (lba || !d->extended || !d->slice.count || d->media.sector_size!=512) return AHCI_FAILED;
        op = WRITE;
    }
#endif
    uint8_t *mem = d->host.memory, *fis = mem + TABLE;
    if (wait_clear(d, p + TFD, 0x88) || get(d,p+CI) || get(d,p+SACT))
        return AHCI_FAILED;
    /* Command list slot 0, 5 dword host-to-device FIS, one PRD for data. */
    for (unsigned i = 0; i < 32; ++i) mem[i] = 0;
    for (unsigned i = 0; i < 144; ++i) fis[i] = 0;
    store(mem, !n ? 5 : op == WRITE ? 0x10045 : 0x10005, 4);
    store(mem+8, d->host.bus+TABLE, 8);
    fis[0] = 0x27;
    fis[1] = 0x80;
    fis[2] = op == IDENTIFY ? 0xec : op == WRITE ? 0x35 :
             op == FLUSH ? 0xea : d->extended ? 0x25 : 0xc8;
    if (op == READ || op == WRITE) {
        store(fis+4, lba, 3);
        fis[7] = 0x40;
        if (d->extended) store(fis+8, lba>>24, 3);
        else fis[7] |= (uint8_t)(lba>>24);
        fis[12] = 1;
    }
    if (n) {
        store(fis+128, d->host.bus+DATA, 8);
        store(fis+140, n-1, 4);
    }
    put(d, p+IS, UINT32_MAX);
    d->host.sync(d->host.context, mem, 1);
    put(d, p+CI, 1);
    for (unsigned i = 0; i < 200000; ++i) {
        if (get(d,p+IS) & 0x7d000000U) return AHCI_FAILED;
        if (!(get(d,p+CI) & 1)) {
            /* The command slot and task-file status can update separately. */
            uint32_t status = get(d,p+TFD);
            if (!(status & 0x88)) {
                d->host.sync(d->host.context, mem, 0);
                return (status & 1) || le32(mem+4) != n ? AHCI_FAILED : 0;
            }
        }
        d->host.delay_us(d->host.context, 10);
    }
    return AHCI_FAILED;
}

static int identify(struct ahci *d)
{
    if (transfer(d, IDENTIFY, 0)) return AHCI_FAILED;
    const uint8_t *id = d->host.memory + DATA;
    struct q9_media *m = &d->media;
    if ((id[1] & 0x80) || (id[99] & 3) != 3) return AHCI_FAILED;
    d->extended = (id[167] & 0xc4) == 0x44;
    m->sectors = d->extended ? le32(id+200) | (uint64_t)le32(id+204)<<32 : le32(id+120);
    if (!m->sectors || m->sectors > (UINT64_C(1) << (d->extended ? 48 : 28)))
        return AHCI_FAILED;
    unsigned words = (id[213] & 0xd0) == 0x50 ? le32(id+234) : 256;
    if (words < 256 || words > 2048 || (words & (words-1))) return AHCI_FAILED;
    m->sector_size = words*2;
    for (unsigned i = 0; i < 40; ++i) {
        unsigned c = id[54+(i^1)];
        m->model[i] = c >= 32 && c < 127 ? (char)c : ' ';
    }
    m->model[40] = 0;
    for (int i = 39; i >= 0 && m->model[i] == ' '; --i) m->model[i] = 0;
    d->ready = 1;
    return 0;
}

int ahci_start(struct ahci *d)
{
    if (d->active) return d->ready ? 0 : AHCI_FAILED;
    if (d->unit >= 32 || !d->host.memory || (d->host.bus & 1023) ||
        d->host.bus > UINT64_MAX-(AHCI_BYTES-1)) return AHCI_FAILED;
    unsigned p = port(d);
    if (!(get(d, PI) & (1U << d->unit)) || (get(d,p+SSTS) & 0xf0f) != 0x103)
        return AHCI_ABSENT;
    if (!(get(d,CAP) >> 31) && d->host.bus > UINT32_MAX-(AHCI_BYTES-1))
        return AHCI_FAILED;
    if (get(d,CAP2) & 1) {
        put(d, BOHC, get(d,BOHC) | 2);
        if (wait_clear(d, BOHC, 17)) return AHCI_FAILED;
    }
    if (!(get(d,GHC) >> 31)) put(d,GHC,get(d,GHC) | 0x80000000U);
    if (get(d,p+CI) || get(d,p+SACT)) return AHCI_FAILED;
    d->command = get(d,p+CMD);
    d->interrupts = get(d,p+IE);
    for (unsigned i = 0; i < 4; ++i) d->saved[i] = get(d,p+4*i);
    put(d,p+IE,0);
    d->active = 1;
    if (halt(d)) goto fail;
    for (unsigned i = 0; i < AHCI_BYTES; ++i) d->host.memory[i] = 0;
    d->host.sync(d->host.context, d->host.memory, 1);
    uint64_t base = d->host.bus;
    put(d,p+CLB, (uint32_t)base);
    put(d,p+CLB+4, base>>32);
    put(d,p+FB, (uint32_t)(base+FIS));
    put(d,p+FB+4, (base+FIS)>>32);
    put(d,p+SERR,UINT32_MAX);
    put(d,p+CMD,(d->command & ~ST) | FRE);
    if (wait_clear(d,p+TFD,0x88)) goto fail;
    if (get(d,p+SIG) != 0x101) {
        return ahci_stop(d) ? AHCI_FAILED : AHCI_ABSENT;
    }
    put(d,p+CMD,d->command | FRE | ST);
    if (!identify(d)) return 0;
fail:
    ahci_stop(d);
    return AHCI_FAILED;
}

int ahci_read(struct ahci *d, uint64_t lba, void *buffer)
{
    if (!d->ready || !buffer || lba >= d->media.sectors) return AHCI_FAILED;
    if (transfer(d, READ, lba)) {
        d->ready = 0;
        return AHCI_FAILED;
    }
    for (unsigned i = 0; i < d->media.sector_size; ++i)
        ((uint8_t *)buffer)[i] = d->host.memory[DATA+i];
    return 0;
}

static int read_gpt(void *state, uint64_t sector, void *data)
{
    return ahci_read(state,sector,data);
}

int ahci_select_q9(struct ahci *d)
{
    d->slice.count=0;
    if (!d->ready || !d->extended || d->media.sector_size!=512) return -1;
    return q9_find_slice(read_gpt,d,d->media.sectors,&d->slice);
}

#ifdef Q9_INSTALL_MEDIA
#include "bios_switch.h"
#endif

int64_t ahci_driver(void *state, uint64_t op, uintptr_t a, uintptr_t b)
{
#ifdef Q9_INSTALL_MEDIA
    if (op==Q9D_CONTROL && a && b==sizeof(struct q9_boot_switch))
        return bios_switch(state,(const struct q9_boot_switch *)a);
#endif
    struct ahci *d = state;
    if (op == Q9D_START || op == Q9D_PROBE) return ahci_start(d) ? -1 : 0;
    if (op == Q9D_STOP) return ahci_stop(d) ? -1 : 0;
    if (!d->ready) return -1;
    if (op == Q9D_BLOCK_INFO && a && b == sizeof(struct q9a_block_info)) {
        struct q9a_block_info *info = (void *)a;
        info->sectors = d->slice.count ? d->slice.count : d->media.sectors;
        info->sector_size = d->media.sector_size;
        info->read_only = !d->slice.count;
        return 0;
    }
    if (op == Q9D_BLOCK_SYNC && d->slice.count) {
        if (!transfer(d,FLUSH,0)) return 0;
        d->ready=0;
        return -1;
    }
    if ((op == Q9D_BLOCK_READ || op == Q9D_BLOCK_WRITE) && a && b == sizeof(struct q9a_block_read)) {
        const struct q9a_block_read *r = (void *)a;
        if (!r->buffer) return -1;
        if (!d->slice.count)
            return op==Q9D_BLOCK_READ && !ahci_read(d,r->sector,r->buffer) ? 0 : -1;
        if (r->sector>=d->slice.count) return -1;
        uint64_t lba=d->slice.start+r->sector;
        if (op==Q9D_BLOCK_READ) return ahci_read(d,lba,r->buffer) ? -1 : 0;
        for (unsigned i=0;i<512;i++) d->host.memory[DATA+i]=((uint8_t *)r->buffer)[i];
        if (!transfer(d,WRITE,lba)) return 0;
        d->ready=0;
        return -1;
    }
    return -1;
}
