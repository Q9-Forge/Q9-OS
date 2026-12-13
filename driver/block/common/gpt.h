/* Validate both GPT copies before granting a partition-relative block view.
 * Deliberately accept only the standard 128 x 128-byte layout on 512B disks. */
#ifndef Q9_GPT_H
#define Q9_GPT_H
#include <stdint.h>
struct q9_slice {
    uint64_t start, count;
    uint8_t guid[16];
};
typedef int (*q9_sector_reader)(void *, uint64_t, void *);

static uint32_t gpt32(const uint8_t *p)
{
    return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24;
}
static uint64_t gpt64(const uint8_t *p)
{
    return gpt32(p) | (uint64_t)gpt32(p+4)<<32;
}
static uint32_t gpt_crc(uint32_t crc, const uint8_t *p, unsigned n)
{
    while (n--) {
        crc ^= *p++;
        for (unsigned i=0; i<8; ++i)
            crc = (crc>>1) ^ (crc&1 ? 0xedb88320U : 0);
    }
    return crc;
}
static int gpt_header(uint8_t *p, uint64_t self, uint64_t other, uint64_t table)
{
    if (gpt64(p)!=UINT64_C(0x5452415020494645) || gpt32(p+8)!=65536 ||
        gpt32(p+12)!=92 || gpt32(p+20) || gpt64(p+24)!=self ||
        gpt64(p+32)!=other || gpt64(p+72)!=table ||
        gpt32(p+80)!=128 || gpt32(p+84)!=128) return -1;
    uint32_t crc=gpt32(p+16);
    for (unsigned i=16;i<20;i++) p[i]=0;
    return ~gpt_crc(~0U,p,92)!=crc;
}
static inline int q9_find_slice(q9_sector_reader read, void *ctx, uint64_t sectors,
                         struct q9_slice *out)
{
    uint8_t a[512], b[512];
    out->count=0;
    if (sectors<68 || read(ctx,0,a) || a[510]!=85 || a[511]!=170 ||
        a[450]!=0xee || gpt32(a+454)!=1 || a[466] || a[482] || a[498] ||
        gpt32(a+458)!=(sectors>UINT32_MAX ? UINT32_MAX : sectors-1)) return -1;
    if (read(ctx,1,a) || read(ctx,sectors-1,b) ||
        gpt_header(a,1,sectors-1,2) || gpt_header(b,sectors-1,1,sectors-33)) return -1;
    for (unsigned i=40;i<72;i++) if (a[i]!=b[i]) return -1;
    uint64_t lo=gpt64(a+40), hi=gpt64(a+48);
    uint32_t expected=gpt32(a+88);
    if (lo<34 || hi>=sectors-33 || lo>hi || expected!=gpt32(b+88)) return -1;
    struct q9_slice found;
    unsigned selected=128;
    uint32_t crc=~0U;
    for (unsigned s=0;s<32;s++) {
        if (read(ctx,2+s,a) || read(ctx,sectors-33+s,b)) return -1;
        for (unsigned i=0;i<512;i++) if (a[i]!=b[i]) return -1;
        crc=gpt_crc(crc,a,512);
        for (unsigned i=0;i<4;i++) {
            const uint8_t *p=a+128*i;
            if (!gpt64(p) && !gpt64(p+8)) continue;
            uint64_t start=gpt64(p+32), end=gpt64(p+40);
            if (start<lo || end>hi || start>end) return -1;
            if (gpt64(p)!=UINT64_C(0x59ef9cb2a70b04be) ||
                gpt64(p+8)!=UINT64_C(0x6361dc5b481bf680)) continue;
            if (selected!=128 || gpt64(p+48) || gpt32(p+56)!=0x00390051 ||
                p[60] || p[61] || (!gpt64(p+16) && !gpt64(p+24))) return -1;
            selected=s*4+i;
            found.start=start;
            found.count=end-start+1;
            for (unsigned j=0;j<16;j++) found.guid[j]=p[16+j];
        }
    }
    if (selected==128 || ~crc!=expected) return -1;
    /* Check all entries, including those before the selected one. */
    crc=~0U;
    for (unsigned s=0;s<32;s++) {
        if (read(ctx,2+s,a)) return -1;
        crc=gpt_crc(crc,a,512);
        for (unsigned i=0;i<4;i++) {
            const uint8_t *p=a+128*i;
            if (s*4+i==selected || (!gpt64(p) && !gpt64(p+8))) continue;
            if (gpt64(p+32)<found.start+found.count && gpt64(p+40)>=found.start)
                return -1;
            if (gpt64(p+16)==gpt64(found.guid) && gpt64(p+24)==gpt64(found.guid+8))
                return -1;
        }
    }
    if (~crc!=expected) return -1;
    *out=found;
    return 0;
}
#endif
