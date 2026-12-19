#include <assert.h>
#include <stdio.h>
#include "probe.h"
struct fixture { uint32_t rev,value,now;unsigned present,reads,writes; };
static uint32_t read_reg(void *p,unsigned at)
{
    struct fixture *f=p;
    if(!at) return f->rev;
    assert(at==0xe14);
    return f->value;
}
static void write_reg(void *p,unsigned at,uint32_t cmd)
{
    struct fixture *f=p;
    assert(at==0xe14 && cmd>>26==10 && !(cmd&0xffff));
    f->writes++;
    if(!f->present || ((cmd>>21)&31)!=1) { f->value=1<<28;return; }
    switch((cmd>>16)&31) {
    case 1: f->value=f->reads++?36:0;break;
    case 2: f->value=0x1234;break;
    case 3: f->value=0x5678;break;
    default:assert(0);
    }
}
static uint32_t millis(void *p){return ((struct fixture*)p)->now++;}
int main(void)
{
    struct fixture f={0};
    struct genet_bus b={&f,read_reg,write_reg,millis};
    struct genet_phy phy;
    assert(genet_probe(&b,&phy)==GENET_UNKNOWN && !f.writes);
    f.rev=6<<24;f.now=UINT32_MAX-3;f.value=1<<29;
    assert(genet_probe(&b,&phy)==GENET_BUSY && !f.writes);
    f.value=0;
    assert(genet_probe(&b,&phy)==GENET_NO_PHY && f.writes==32);
    f.present=1;
    assert(!genet_probe(&b,&phy) && phy.id==0x12345678 && phy.address==1);
    assert(phy.linked && phy.autoneg_complete && f.reads==2);
    puts("PASS GENET v5 discovery, absent PHY, busy timeout and latched status");
}
