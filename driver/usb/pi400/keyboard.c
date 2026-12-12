/* Pi 400 VL805 keyboard backend. Hardware testing is required for this profile. */
#include "pcie.h"
#include "pi400/native/memory_layout.h"
#include "../xhci/xhci.h"
#include "drivers/native.h"
static struct q9a_driver_services services;
static void q9_pi_video_put(unsigned char c) { if(services.diagnostic) services.diagnostic(c); }
static int q9_pi_vl805_reset(void)
{
    volatile uint32_t m[7] __attribute__((aligned(16)))={28,0,0x30058,4,4,0x100000,0};
    return services.mailbox(m) && m[4]==0x80000004?0:-1;
}
static struct q9_xhci controller;
static struct q9_usb_bus bus;
/* Dedicated DMA ownership: retained allocations cannot corrupt the process heap. */
#define DMA_BYTES Q9_PI_XHCI_BYTES
#define DMA_UNIT 64U
static unsigned char local_dma[DMA_BYTES] __attribute__((aligned(4096)));
static unsigned char *dma;
static unsigned char used[DMA_BYTES/DMA_UNIT];
static uint64_t frequency;
static unsigned int ready,last_keys,last_errors;
static void text(const char *s) { while(*s) q9_pi_video_put((unsigned char)*s++); }
static void report(void *ctx,const char *label,uint32_t value)
{
    (void)ctx;text(label);text(": ");
    for(unsigned int i=0;i<8;i++) q9_pi_video_put("0123456789abcdef"[(value>>(28-4*i))&15]);
    text("\r\n");
}
static void diagnostic(void *ctx,const char *label,uint32_t value)
{
#if Q9A_PI_DEBUG
    report(ctx,label,value);
#else
    (void)ctx;(void)label;(void)value;
#endif
}
static uint32_t milliseconds(void *ctx)
{
    (void)ctx;uint64_t t;__asm__ volatile("mrs %0,cntpct_el0":"=r"(t));
    return (uint32_t)(t/(frequency/1000));
}
static void delay(void *ctx,unsigned int ms)
{
    uint32_t start=milliseconds(ctx);
    while((uint32_t)(milliseconds(ctx)-start)<ms) __asm__ volatile("yield");
}
static uint32_t read32(uintptr_t base,unsigned int off)
{
    uint32_t v=*(volatile uint32_t *)(base+off);
    __asm__ volatile("dsb sy":::"memory");return v;
}
static void write32(uintptr_t base,unsigned int off,uint32_t v)
{
    *(volatile uint32_t *)(base+off)=v;__asm__ volatile("dsb sy":::"memory");
}
static uint32_t pci_read(void *ctx,unsigned int off)
{ (void)ctx;return read32(Q9_PI_PCIE_BASE,off); }
static void pci_write(void *ctx,unsigned int off,uint32_t value)
{ (void)ctx;write32(Q9_PI_PCIE_BASE,off,value); }
static uint32_t hc_read(void *ctx,unsigned int off)
{ (void)ctx;return off<0x100000 ? read32(Q9_PI_XHCI_CPU,off):UINT32_MAX; }
static void hc_write(void *ctx,unsigned int off,uint32_t value)
{ (void)ctx;if(off<0x100000) write32(Q9_PI_XHCI_CPU,off,value); }
static int firmware(void *ctx) { (void)ctx;return q9_pi_vl805_reset(); }
static void *allocate(void *ctx,size_t size,size_t alignment,uint64_t *address)
{
    (void)ctx;
    if(!size || size>DMA_BYTES || !alignment || (alignment&(alignment-1))) return 0;
    if(alignment<DMA_UNIT) alignment=DMA_UNIT;
    size_t count=(size+DMA_UNIT-1)/DMA_UNIT;
    for(size_t i=0;i<=sizeof(used)-count;i++) {
        uintptr_t p=(uintptr_t)&dma[i*DMA_UNIT];
        if(p&(alignment-1)) continue;
        size_t j=0;while(j<count && !used[i+j]) j++;
        if(j!=count) { i+=j;continue; }
        if(p>=Q9_PI_DMA_LIMIT || size>Q9_PI_DMA_LIMIT-p) return 0;
        for(j=0;j<count;j++) used[i+j]=1;
        *address=p;return (void *)p;
    }
    return 0;
}
static void release(void *ctx,void *ptr,size_t size)
{
    (void)ctx;uintptr_t base=(uintptr_t)dma,p=(uintptr_t)ptr;
    if(p<base || p-base>=DMA_BYTES || (p-base)%DMA_UNIT || !size || size>DMA_BYTES-(p-base)) return;
    size_t first=(p-base)/DMA_UNIT,count=(size+DMA_UNIT-1)/DMA_UNIT;
    for(size_t i=0;i<count;i++) used[first+i]=0;
}
static void sync_dma(void *ctx,void *ptr,size_t size,int to_device)
{
    (void)ctx;(void)ptr;(void)size;(void)to_device;
    /* Rings and payloads are uncached. Order all accesses across ownership changes. */
    __asm__ volatile("dsb sy":::"memory");
}
void q9_pi_keyboard_init(void)
{

    uint64_t control;
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(frequency));
    __asm__ volatile("mrs %0,sctlr_el1":"=r"(control));
    if(frequency<1000 || (control&5)==4) { report(0,"Keyboard unsupported CPU state",(uint32_t)control);return; }
    dma=(control&1)?(unsigned char *)(uintptr_t)Q9_PI_XHCI_POOL:local_dma;
    for(unsigned i=0;i<DMA_BYTES;++i) dma[i]=0;
    const struct q9_pi_pcie_ops pci={0,pci_read,pci_write,delay,firmware,diagnostic};
    int status=q9_pi_pcie_start(&pci);
    if(status) { report(0,"Keyboard PCIe failure",(uint32_t)-status);return; }
    diagnostic(0,"xHCI capabilities",hc_read(0,0));
    const struct q9_xhci_platform platform={0,hc_read,hc_write,allocate,release,sync_dma,milliseconds,delay};
    struct q9_usb_controller hc;
    if(q9_xhci_init(&controller,&platform,&hc)) { text("Keyboard xHCI initialization failed\r\n");return; }
    /* PPC-capable root hubs need port power before a connection can be observed.
     * Write only PP: PED and the change bits have write-one side effects. */
    if(hc_read(0,0x10)&8) {
        for(unsigned int port=0;port<controller.ports;port++) {
            unsigned int off=controller.operational+0x400+port*16;
            if(!(hc_read(0,off)&(1U<<9))) hc_write(0,off,1U<<9);
        }
        delay(0,20);
    }
    for(unsigned int port=0;port<controller.ports;port++)
        diagnostic(0,"USB root port status",hc_read(0,controller.operational+0x400+port*16));
    if(q9_usb_init(&bus,&hc)) { (void)q9_xhci_shutdown(&controller);return; }
    bus.window_keys=1;
    ready=1;
}
int q9_pi_keyboard_getchar(void)
{
    if(!ready) return -1;
    q9_usb_poll(&bus);
    unsigned int keys=0;
    for(unsigned int i=0;i<Q9_USB_DEVICES;i++)
        if(bus.devices[i].active==1) keys+=bus.devices[i].keyboards;
    if(keys!=last_keys) { diagnostic(0,"USB keyboards",keys);last_keys=keys; }
    if(bus.errors!=last_errors) { report(0,"USB host errors",bus.errors);last_errors=bus.errors; }
    return q9_usb_getchar(&bus);
}

int q9_pi_keyboard_stop(void)
{
    if(!controller.started) return 0;
    if(q9_xhci_shutdown(&controller)) return -1;
    ready=0;return 0;
}

int64_t q9a_driver_dispatch(void *data,uint64_t operation,uintptr_t a,uintptr_t b)
{
    (void)data;(void)b;
    switch(operation) {
    case Q9D_START:
        if(!a || ((const struct q9a_driver_services *)a)->abi!=Q9A_DRIVER_ABI) return -1;
        services=*(const struct q9a_driver_services *)a;
        if(!services.mailbox) return -1;
        q9_pi_keyboard_init();return ready?0:-1;
    case Q9D_MOUSE: return ready?q9_usb_mouse_event(&bus):-1;
    case Q9D_READ: return q9_pi_keyboard_getchar();
    case Q9D_STOP: return q9_pi_keyboard_stop();
    default:return -1;
    }
}
