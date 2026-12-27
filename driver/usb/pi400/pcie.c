/* Original Q9 BCM2711 platform implementation. Register definitions checked against:
 * https://github.com/u-boot/u-boot/blob/master/drivers/pci/pcie_brcmstb.c
 * https://github.com/torvalds/linux/blob/v6.12/arch/arm/boot/dts/broadcom/bcm2711.dtsi
 * https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/reset/reset-raspberrypi.c
 * Only the fixed Pi 400 link to bus 1, device 0, function 0 is supported.
 */
#include "pcie.h"
static uint32_t rd(const struct q9_pi_pcie_ops *o, unsigned int r)
{ return o->read(o->ctx,r); }
static void wr(const struct q9_pi_pcie_ops *o, unsigned int r,uint32_t v)
{ o->write(o->ctx,r,v); }
static void bits(const struct q9_pi_pcie_ops *o,unsigned int r,uint32_t clear,uint32_t set)
{ wr(o,r,(rd(o,r)&~clear)|set); }
static int link_up(const struct q9_pi_pcie_ops *o)
{ return (rd(o,0x4068)&0xb0)==0xb0; }
static int wait_link(const struct q9_pi_pcie_ops *o)
{
    for(unsigned int n=0;n<100;n++) {
        if(link_up(o)) return 0;
        o->delay(o->ctx,5);
    }
    return -1;
}
int q9_pi_pcie_start(const struct q9_pi_pcie_ops *o)
{
    /* Reset before reading link status. A pre-reset read of 0x4068 stalled
     * a Pi 400 for 10.8 seconds even with diagnostic output disabled.
     * wait_link checks the status after the bridge and SerDes are ready. */
    bits(o,0x9210,0,3); o->delay(o->ctx,1);
    bits(o,0x9210,2,0); bits(o,0x4204,0x08000000,0);
    o->delay(o->ctx,1);
    /* 128-byte bursts; one 1 GiB inbound window, PCI DMA address == CPU address.
     * All allocations are in the low-memory native kernel reservation. */
    bits(o,0x4008,0xf8300000,0x78003480);
    wr(o,0x402c,0); wr(o,0x403c,0);
    wr(o,0x4034,15); wr(o,0x4038,0);
    wr(o,0x4510,0xffffffff); wr(o,0x4508,0xffffffff);
    /* Keep the link at Gen2 and do not advertise ASPM in this polled profile. */
    bits(o,0x00b8,15,2); bits(o,0x00dc,15,2);
    bits(o,0x04dc,0xc00,0);
    bits(o,0x9210,1,0); o->delay(o->ctx,100);
    if(wait_link(o)) { o->report(o->ctx,"PCIe link failed",rd(o,0x4068));return -1; }
    /* Map 1 MiB of CPU 0x600000000 to PCI 0xf8000000. */
    wr(o,0x400c,Q9_PI_XHCI_BUS); wr(o,0x4010,0);
    wr(o,0x4070,0); wr(o,0x4080,6); wr(o,0x4084,6);
    bits(o,0x0188,12,0); bits(o,0x043c,0xffffff,0x060400);
    wr(o,0x18,0x00010100); /* primary 0, secondary/subordinate 1 */
    wr(o,0x20,0xf800f800); /* bridge memory base and inclusive limit */
    wr(o,0x24,0x0000fff0); /* disable prefetchable bridge window */
    wr(o,0x04,0x00000406); /* memory, bus master, INTx disabled */
    wr(o,0x9000,0x00100000); /* downstream configuration window */
    uint32_t id=rd(o,0x8000),classcode=rd(o,0x8008)>>8;
    o->report(o->ctx,"PCIe endpoint",id);
    if(id!=0x34831106 || classcode!=0x0c0330) return -2;
    uint32_t bar=rd(o,0x8010);
    if((bar&7)!=4) return -3; /* VL805's 64-bit memory BAR */
    wr(o,0x8004,0x400); wr(o,0x8010,Q9_PI_XHCI_BUS); wr(o,0x8014,0);
    wr(o,0x8004,0x406);
    /* VideoCore supplies VL805 firmware on boards without a dedicated EEPROM. */
    if(o->firmware_reset(o->ctx)) return -4;
    o->delay(o->ctx,10);
    if(wait_link(o)) return -5;
    wr(o,0x9000,0x00100000);
    if(rd(o,0x8000)!=id) return -6;
    wr(o,0x8010,Q9_PI_XHCI_BUS); wr(o,0x8014,0); wr(o,0x8004,0x406);
    if((rd(o,0x8010)&~15U)!=Q9_PI_XHCI_BUS || rd(o,0x8014) ||
       (rd(o,0x8004)&6)!=6) return -7;
    o->report(o->ctx,"PCIe ready",rd(o,0x4068));
    return 0;
}
