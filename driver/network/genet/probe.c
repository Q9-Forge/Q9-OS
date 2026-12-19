#include "probe.h"
enum {
    REVISION=0, MDIO=0x800+0x614, BUSY=1u<<29, FAIL=1u<<28,
    READ=2u<<26, STATUS=1, ID_HIGH=2, ID_LOW=3
};
static int wait_idle(const struct genet_bus *b,uint32_t *value)
{
    uint32_t start=b->millis(b->context);
    for(unsigned polls=0;polls<100000;polls++) {
        *value=b->read(b->context,MDIO);
        if(!(*value&BUSY)) return 0;
        if(b->millis(b->context)-start>=10) break;
    }
    return GENET_BUSY;
}
static int mdio(const struct genet_bus *b,unsigned phy,unsigned reg)
{
    uint32_t value;
    if(wait_idle(b,&value)) return GENET_BUSY;
    b->write(b->context,MDIO,BUSY|READ|(phy<<21)|(reg<<16));
    if(wait_idle(b,&value)) return GENET_BUSY;
    return value&FAIL?GENET_READ_ERROR:(int)(value&65535);
}
int genet_probe(const struct genet_bus *b,struct genet_phy *out)
{
    *out=(struct genet_phy){0};
    if(((b->read(b->context,REVISION)>>24)&15)!=6) return GENET_UNKNOWN;
    for(unsigned i=0;i<32;i++) {
        int hi=mdio(b,i,ID_HIGH);
        if(hi==GENET_BUSY) return hi;
        if(hi<0 || hi==65535) continue;
        int lo=mdio(b,i,ID_LOW);
        if(lo==GENET_BUSY) return lo;
        if(lo<0 || (!hi && !lo)) continue;
        /* Read twice to clear any latched link-down indication. */
        int status=mdio(b,i,STATUS);
        if(status>=0) status=mdio(b,i,STATUS);
        if(status<0) return status;
        if(status==65535) continue;
        out->id=(uint32_t)hi<<16 | (unsigned)lo;
        out->address=i;
        out->linked=!!(status&4);
        out->autoneg_complete=!!(status&32);
        return 0;
    }
    return GENET_NO_PHY;
}
