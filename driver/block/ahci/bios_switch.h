/* Only linked into the PC installer. Accept the compiled-in Q9 BIOS stub
 * or the original empty protective MBR. Preserve the GPT protective entry. */
#include "q9_install.h"
#include "q9endian.h"
#include "install_stub.h"

static int valid_code(const uint8_t *p, const struct q9_slice *s)
{
    unsigned i=0;
    while (i<440 && !p[i]) ++i;
    if (i==440) return 1;
    for (i=0;i<440;i++)
        if ((i<252 || i>=436) && p[i]!=install_stub[i]) return 0;
    unsigned total=0;
    for (i=256;i<436;i+=6) {
        uint32_t start=q9_getle32(p,i), n=q9_getle16(p,i+4);
        if (!n) {
            for (;i<436;i++) if (p[i]) return 0;
            break;
        }
        if (start<s->start || (uint64_t)start+n>s->start+s->count) return 0;
        total+=n;
    }
    return total>=4257 && total<=7713;
}

static int bios_switch(struct ahci *d,const struct q9_boot_switch *request)
{
    uint8_t current[512];
    struct q9_slice slice;
    if (!d->ready || !d->slice.count || d->media.sector_size!=512 ||
        q9_find_slice(read_gpt,d,d->media.sectors,&slice) ||
        slice.start!=d->slice.start || slice.count!=d->slice.count) return -1;
    for (unsigned i=0;i<16;i++)
        if (slice.guid[i]!=request->id.guid[i] || slice.guid[i]!=d->slice.guid[i]) return -1;
    if (ahci_read(d,0,current)) return -1;
    for (unsigned i=0;i<512;i++) if (current[i]!=request->before[i]) return -1;
    for (unsigned i=462;i<510;i++) if (current[i]) return -1;
    for (unsigned i=0;i<440;i++) current[i]=request->code[i];
    if (!valid_code(request->before,&slice) || !valid_code(current,&slice)) return -1;
    for (unsigned i=0;i<512;i++) d->host.memory[DATA+i]=current[i];
    if (transfer(d,BOOT_SWITCH,0) || transfer(d,FLUSH,0) || ahci_read(d,0,current)) {
        d->ready=0;
        return -1;
    }
    for (unsigned i=0;i<512;i++)
        if (current[i]!=(i<440?request->code[i]:request->before[i])) return -1;
    return 0;
}
