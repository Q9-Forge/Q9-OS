/* Fake register fabric checks failure boundaries without accessing hardware. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../../../../driver/usb/pi400/pcie.h"
struct fake {
    uint32_t regs[0x10000/4];
    unsigned int time,config_reads,firmware_calls;
    int no_link,wrong_id,bad_bar,firmware_error,lost_link,corrupt_bar;
};
static uint32_t read_reg(void *ctx,unsigned int off)
{
    struct fake *f=ctx;assert(off<sizeof(f->regs) && !(off&3));
    if(off==0x4068) assert(f->time>=102 && !(f->regs[0x9210/4]&3));
    if(off==0x4068) return !f->no_link && !(f->lost_link && f->firmware_calls) &&
        !(f->regs[0x9210/4]&3) && f->time>=100 ? 0xb0:0x80;
    if(off>=0x8000 && off<0x9000) {
        assert(read_reg(ctx,0x4068)==0xb0); /* never probe an inactive link */
        assert(f->regs[0x9000/4]==0x100000);f->config_reads++;
    }
    if(off==0x8000) return f->wrong_id?0xffffffff:0x34831106;
    if(off==0x8008) return 0x0c033001;
    if(off==0x8010) return f->bad_bar?1:(f->regs[off/4]|4);
    return f->regs[off/4];
}
static void write_reg(void *ctx,unsigned int off,uint32_t value)
{
    struct fake *f=ctx;assert(off<sizeof(f->regs) && !(off&3));
    if(off==0x8010 && f->corrupt_bar) value=0;
    f->regs[off/4]=value;
}
static void delay(void *ctx,unsigned int ms) { ((struct fake *)ctx)->time+=ms; }
static int firmware(void *ctx) { struct fake *f=ctx;f->firmware_calls++;return f->firmware_error; }
static void report(void *ctx,const char *label,uint32_t value) { (void)ctx;(void)label;(void)value; }
int main(void)
{
    struct fake f={0};struct q9_pi_pcie_ops ops={&f,read_reg,write_reg,delay,firmware,report};
    assert(q9_pi_pcie_start(&ops)==0 && f.firmware_calls==1);
    assert(f.regs[0x4034/4]==15 && f.regs[0x4038/4]==0); /* low 1 GiB identity DMA */
    assert(f.regs[0x4080/4]==6 && f.regs[0x4084/4]==6);
    assert(f.regs[0x4070/4]==0 && f.regs[0x400c/4]==Q9_PI_XHCI_BUS);
    assert(f.regs[0x8010/4]==Q9_PI_XHCI_BUS && (f.regs[0x8004/4]&6)==6);
    memset(&f,0,sizeof(f));f.no_link=1;
    assert(q9_pi_pcie_start(&ops)==-1 && !f.config_reads && f.time<1000);
    memset(&f,0,sizeof(f));f.wrong_id=1;
    assert(q9_pi_pcie_start(&ops)==-2 && !f.firmware_calls);
    memset(&f,0,sizeof(f));f.bad_bar=1;
    assert(q9_pi_pcie_start(&ops)==-3 && !f.firmware_calls);
    memset(&f,0,sizeof(f));f.firmware_error=1;assert(q9_pi_pcie_start(&ops)==-4);
    memset(&f,0,sizeof(f));f.lost_link=1;assert(q9_pi_pcie_start(&ops)==-5);
    memset(&f,0,sizeof(f));f.corrupt_bar=1;assert(q9_pi_pcie_start(&ops)==-7);
    puts("PASS Pi PCIe mapping, timeout, wrong endpoint, firmware and BAR failure boundaries");
}
