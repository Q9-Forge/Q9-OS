/* Report raw device geometry and partition extents. Never mount a volume. */
#include "q9rt.h"
#include "q9media.h"

static uint32_t u32(const uint8_t *p)
{
    return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24;
}

static uint64_t u64(const uint8_t *p)
{
    return u32(p) | (uint64_t)u32(p+4)<<32;
}

static void number(uint64_t n)
{
    char buf[21], *p = buf + 20;
    *p = 0;
    do {
        uint64_t q = 0;
        unsigned rem = 0;
        for (unsigned bit = 64; bit--;) {
            rem = rem*2 + ((n>>bit)&1);
            q = q*2 + (rem >= 10);
            if (rem >= 10) rem -= 10;
        }
        *--p = '0'+rem;
        n = q;
    } while (n);
    q9_puts(1,p);
}

static uint32_t crc32(uint32_t crc, const uint8_t *data, unsigned count)
{
    while (count--) {
        crc ^= *data++;
        for (unsigned i = 0; i < 8; ++i)
            crc = (crc>>1) ^ ((crc&1) ? 0xedb88320U : 0);
    }
    return crc;
}

struct header {
    uint64_t first, last, table, id[2];
    unsigned count, crc;
};

static int check_gpt(int fd, const struct q9_media *m, uint64_t at, struct header *h)
{
    struct q9_sector r;
    r.lba = at;
    uint8_t *p = r.data;
    if (q9_getstat(fd,Q9_SS_SECTOR,&r) || u64(p) != UINT64_C(0x5452415020494645) ||
        u64(p+24) != at || u64(p+32) != m->sectors-at || u32(p+84) != 128) return 1;
    unsigned len = u32(p+12), crc = u32(p+16);
    if (len < 92 || len > m->sector_size) return 1;
    for (unsigned i = 16; i < 20; ++i) p[i] = 0;
    if (~crc32(~0U,p,len) != crc) return 1;
    h->first = u64(p+40);
    h->last = u64(p+48);
    h->id[0] = u64(p+56);
    h->id[1] = u64(p+64);
    h->table = u64(p+72);
    h->count = u32(p+80);
    h->crc = u32(p+88);
    if (!h->count || h->count > 1024 || h->first > h->last || h->last >= m->sectors-1 ||
        h->table < 2 || h->table >= m->sectors-1) return 1;
    unsigned bytes = h->count*128;
    unsigned size = (bytes+m->sector_size-1)/m->sector_size;
    if (at == 1 ? h->table+size > h->first :
        (h->table <= h->last || size > at-h->table)) return 1;
    crc = ~0U;
    for (r.lba = h->table; bytes; ++r.lba) {
        if (q9_getstat(fd,Q9_SS_SECTOR,&r)) return 1;
        unsigned n = bytes < m->sector_size ? bytes : m->sector_size;
        crc = crc32(crc,p,n);
        bytes -= n;
    }
    return ~crc != h->crc;
}

static void filesystem(int fd, unsigned size, uint64_t start, uint64_t end)
{
    struct q9_sector r;
    if (start > end || end-start < 1024/size) return;
    r.lba = start + 1024/size;
    if (q9_getstat(fd,Q9_SS_SECTOR,&r)) return;
    const uint8_t *sb = r.data + 1024%size;
    if (sb[56] != 0x53 || sb[57] != 0xef) return;
    unsigned log = u32(sb+24);
    if (log > 6) return;
    uint64_t free = u32(sb+12), blocks = u32(sb+4);
    if (u32(sb+96) & 0x80) {
        free |= (uint64_t)u32(sb+344)<<32;
        blocks |= (uint64_t)u32(sb+336)<<32;
    }
    q9_puts(1,(u32(sb+96)&0x40) ? " ext4" : " ext");
    q9_puts(1," blocks ");
    number(blocks);
    q9_puts(1," x ");
    number(1024U<<log);
    q9_puts(1," free ");
    number(free);
}

static int inspect(int fd)
{
    struct q9_media m;
    struct q9_sector r;
    if (q9_getstat(fd,Q9_SS_MEDIA,&m) || m.sectors < 2 ||
        m.sector_size < 512 || m.sector_size > sizeof(r.data) ||
        (m.sector_size & (m.sector_size-1))) return 1;
    q9_puts(1,m.model);
    q9_puts(1,"  sectors ");
    number(m.sectors);
    q9_puts(1," x ");
    number(m.sector_size);
    q9_puts(1," bytes\r");
    r.lba = 0;
    if (q9_getstat(fd,Q9_SS_SECTOR,&r)) return 1;
    if (r.data[510] != 85 || r.data[511] != 170) {
        q9_puts(1,"No MBR signature\r");
        return 0;
    }
    int gpt = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t *p = r.data+446+i*16;
        if (!p[4]) continue;
        if (p[4] == 0xee) gpt = 1;
        q9_puts(1,"MBR ");
        number(i+1);
        q9_puts(1," type ");
        q9_puthex8(1,p[4]);
        q9_puts(1," start ");
        number(u32(p+8));
        q9_puts(1," count ");
        number(u32(p+12));
        q9_puts(1,"\r");
    }
    if (!gpt) return 0;
    struct header h, backup;
    if (check_gpt(fd,&m,1,&h) || check_gpt(fd,&m,m.sectors-1,&backup) ||
        h.first != backup.first || h.last != backup.last || h.count != backup.count ||
        h.crc != backup.crc || h.id[0] != backup.id[0] || h.id[1] != backup.id[1]) {
        q9_puts(1,"GPT validation failed\r");
        return 1;
    }
    uint64_t first = h.table;
    unsigned entries = h.count;
    q9_puts(1,"GPT usable ");
    number(h.first);
    q9_puts(1,"..");
    number(h.last);
    q9_puts(1," (both copies checked)\r");
    for (unsigned i = 0; i < entries; ++i) {
        unsigned offset = i*128 % m.sector_size;
        if (!offset) {
            r.lba = first++;
            if (q9_getstat(fd,Q9_SS_SECTOR,&r)) return 1;
        }
        const uint8_t *p = r.data+offset;
        if (!u64(p) && !u64(p+8)) continue;
        q9_puts(1,"GPT ");
        number(i+1);
        q9_puts(1," type ");
        q9_puthex32(1,u32(p));
        q9_puts(1," start ");
        number(u64(p+32));
        q9_puts(1," end ");
        number(u64(p+40));
        if (u64(p+32) < h.first || u64(p+40) > h.last || u64(p+32) > u64(p+40))
            return 1;
        if (p[56] || p[57]) {
            char name[37];
            unsigned len = 0;
            while (len < 36) {
                unsigned c = p[56+len*2] | p[57+len*2]<<8;
                if (!c) break;
                name[len++] = c >= 32 && c < 127 ? (char)c : '?';
            }
            name[len] = 0;
            q9_puts(1," ");
            q9_puts(1,name);
        }
        uint64_t sectors = u64(p+40) - u64(p+32) + 1;
        unsigned per_mib = 1048576U/m.sector_size;
        q9_puts(1," ");
        while (per_mib > 1) {
            sectors >>= 1;
            per_mib >>= 1;
        }
        number(sectors);
        q9_puts(1," MiB");
        if (u64(p) == UINT64_C(0x11d2f81fc12a7328) && u64(p+8) == UINT64_C(0x3bc93ec9a0004bba))
            q9_puts(1," EFI");
        if (u64(p) == UINT64_C(0x477284830fc63daf) && u64(p+8) == UINT64_C(0xe47d47d8693d798e))
            filesystem(fd,m.sector_size,u64(p+32),u64(p+40));
        q9_puts(1,"\r");
    }
    return 0;
}

static int scan(void)
{
    int found = 0, error = 0;
    char name[] = "/hd0";
    for (char i = '0'; i <= '5'; ++i) {
        name[3] = i;
        int fd = q9_open(name,Q9_READ);
        if (fd == -246 || fd == -216 || fd == -221) continue;
        q9_puts(1,name);
        q9_puts(1," ");
        if (fd < 0) {
            q9_puts(1,"open error ");
            number(-fd);
            q9_puts(1,"\r");
            error = 1;
            continue;
        }
        found = 1;
        if (inspect(fd)) {
            q9_puts(1,"Read error or unsupported table\r");
            error = 1;
        }
        q9_close(fd);
    }
    if (!found && !error) q9_puts(1,"No disks detected\r");
    return error;
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    (void)state;
    (void)fp;
    return scan();
}

int q9a_program(const char *args)
{
    (void)args;
    return scan();
}
