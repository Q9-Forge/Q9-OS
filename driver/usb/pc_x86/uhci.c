/* Intel UHCI, with a polled control queue and polled data endpoint queues.
 * DMA uses the native PC driver's private, identity-mapped low memory. */
#include "uhci.h"
#include "pci_config.h"
#include "q9k_string.h"

enum {
    CONTROLLERS=4, PORTS=2, LEVELS=8, ENDPOINTS=32,
    COMMAND=0, STATUS=2, INTERRUPT=4, FRAME=6, FRAME_BASE=8, PORT=16,
    RUN=1, HOST_RESET=2, CONFIGURED=64, MAX_PACKET_64=128, HALTED=32,
    CONNECTED=1, CONNECT_CHANGE=2, ENABLED=4, ENABLE_CHANGE=8,
    LOW_SPEED=256, RESET=512, PORT_VALID=128,
    TERMINATE=1, LINK_QH=2, ACTIVE=1U<<23, NAK=1U<<19,
    ERRORS=(1U<<22)|(1U<<21)|(1U<<20)|(1U<<18)|(1U<<17),
    TD_LOW_SPEED=1U<<26, TD_RETRIES=3U<<27,
    PID_SETUP=0x2d, PID_IN=0x69, PID_OUT=0xe1
};

struct td {
    uint32_t link;
    volatile uint32_t status;
    uint32_t token, buffer;
};
struct qh {
    volatile uint32_t next, element;
    uint32_t reserved[2];
};
struct data_endpoint {
    _Alignas(16) struct qh queue;
    struct td td;
    uint8_t packet[64];
    uint8_t *buffer;
    unsigned device, endpoint, size, level, toggle;
    unsigned length, transferred, chunk, bulk;
};
struct controller {
    _Alignas(4096) uint32_t frames[1024];
    _Alignas(16) struct qh interval[LEVELS], control;
    struct td transaction;
    uint8_t packet[64];
    struct data_endpoint endpoints[ENDPOINTS];
    uint16_t io;
};
struct device {
    struct controller *hc;
    unsigned speed, packet;
};

static struct controller controllers[CONTROLLERS];
static struct device devices[Q9_USB_DEVICES];
static unsigned controller_count;
static uint32_t (*clock_ms)(void *);
static void (*pause_ms)(void *, unsigned);

static uint32_t dma(const void *address) { return (uint32_t)(uintptr_t)address; }
static void barrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
static uint16_t in16(unsigned port)
{
    uint16_t value;
    __asm__ volatile("inw %1,%0" : "=a"(value) : "d"((uint16_t)port));
    return value;
}
static void out16(unsigned port, uint16_t value)
{
    __asm__ volatile("outw %0,%1" :: "a"(value), "d"((uint16_t)port) : "memory");
}
static void out32(unsigned port, uint32_t value)
{
    __asm__ volatile("outl %0,%1" :: "a"(value), "d"((uint16_t)port) : "memory");
}
static int wait16(unsigned port, uint16_t mask, uint16_t expected, unsigned timeout)
{
    uint32_t start=clock_ms(0);
    do {
        if((in16(port)&mask)==expected) return 0;
        __asm__ volatile("pause");
    } while(clock_ms(0)-start<timeout);
    return -1;
}
static struct controller *root(unsigned port)
{
    if(!port || port>controller_count*PORTS) return NULL;
    return &controllers[(port-1)/PORTS];
}
static unsigned root_reg(struct controller *hc, unsigned port)
{
    return hc->io+PORT+2*((port-1)%PORTS);
}
static unsigned ports(void *ctx)
{
    (void)ctx;
    return controller_count*PORTS;
}
static int port_status(void *ctx, unsigned port, unsigned *speed)
{
    (void)ctx;
    struct controller *hc=root(port);
    if(!hc) return -1;
    uint16_t state=in16(root_reg(hc,port));
    if(!(state&PORT_VALID) || state==UINT16_MAX) return -1;
    *speed=(state&LOW_SPEED)?Q9_USB_LOW:Q9_USB_FULL;
    return (state&CONNECTED)!=0;
}
static int port_changed(void *ctx,unsigned port)
{
    (void)ctx;
    struct controller *hc=root(port);
    if(!hc) return 0;
    unsigned reg=root_reg(hc,port);
    uint16_t state=in16(reg);
    return state!=UINT16_MAX && (state&CONNECT_CHANGE)!=0;
}
static int port_reset(void *ctx, unsigned port, unsigned *speed)
{
    struct controller *hc=root(port);
    if(port_status(ctx,port,speed)!=1) return -1;
    unsigned reg=root_reg(hc,port);
    out16(reg,RESET);
    pause_ms(0,50);
    out16(reg,0);
    pause_ms(0,2);
    out16(reg,CONNECT_CHANGE|ENABLE_CHANGE);
    out16(reg,ENABLED);
    if(wait16(reg,CONNECTED|ENABLED,CONNECTED|ENABLED,20)) return -1;
    return port_status(ctx,port,speed)==1?0:-1;
}

static void arm(struct qh *queue, struct td *td, unsigned address, unsigned speed,
                unsigned ep, unsigned pid, unsigned toggle, void *buffer, unsigned length)
{
    td->link=TERMINATE;
    td->token=pid|(address<<8)|(ep<<15)|(toggle<<19)|(((length-1)&0x7ffU)<<21);
    td->buffer=dma(buffer);
    td->status=ACTIVE|TD_RETRIES|(speed==Q9_USB_LOW?TD_LOW_SPEED:0)|0x7ffU;
    barrier();
    queue->element=dma(td);
}
static int transaction(struct device *d, unsigned address, unsigned ep, unsigned pid, unsigned toggle,
                       void *buffer, unsigned length, unsigned *actual)
{
    struct controller *hc=d->hc;
    uint32_t start=clock_ms(0);
    if(pid!=PID_IN && length) memcpy(hc->packet,buffer,length);
    arm(&hc->control,&hc->transaction,address,d->speed,ep,pid,toggle,hc->packet,length);
    do {
        uint32_t status=hc->transaction.status;
        if(!(status&ACTIVE)) {
            if(status&ERRORS) break;
            if(hc->control.element==TERMINATE) {
                unsigned count=((status&0x7ffU)+1)&0x7ffU;
                if(count>length) break;
                if(pid==PID_IN && count) memcpy(buffer,hc->packet,count);
                *actual=count;
                return 0;
            }
        }
        __asm__ volatile("pause");
    } while(clock_ms(0)-start<100);
    hc->control.element=TERMINATE;
    barrier();
    pause_ms(0,2); /* The controller may have fetched the old queue element. */
    return -1;
}
static int control_transfer(struct device *d, unsigned address,
                            const struct q9_usb_setup *setup, void *data, unsigned *actual)
{
    unsigned transferred=0,count=0,toggle=1;
    unsigned pid=(setup->type&0x80)?PID_IN:PID_OUT;
    uint8_t packet[8]={setup->type,setup->request,setup->value,setup->value>>8,
                       setup->index,setup->index>>8,setup->length,setup->length>>8};
    *actual=0;
    if(transaction(d,address,0,PID_SETUP,0,packet,sizeof(packet),&count) || count!=sizeof(packet)) return -1;
    while(transferred<setup->length) {
        unsigned length=setup->length-transferred;
        if(length>d->packet) length=d->packet;
        if(transaction(d,address,0,pid,toggle,(uint8_t *)data+transferred,length,&count)) return -1;
        transferred+=count;
        if(count<length) {
            if(pid==PID_OUT) return -1;
            break;
        }
        toggle^=1;
    }
    if(transaction(d,address,0,pid==PID_IN?PID_OUT:PID_IN,1,NULL,0,&count)) return -1;
    *actual=transferred;
    return 0;
}
static struct device *device(unsigned address)
{
    if(!address || address>Q9_USB_DEVICES || !devices[address-1].hc) return NULL;
    return &devices[address-1];
}
static int open_device(void *ctx, unsigned parent, unsigned port, unsigned speed, unsigned *address)
{
    (void)ctx;
    struct device *hub=parent?device(parent):NULL;
    struct controller *hc=parent?(hub?hub->hc:NULL):root(port);
    if(!hc || (speed!=Q9_USB_FULL && speed!=Q9_USB_LOW)) return -1;
    for(unsigned i=0;i<Q9_USB_DEVICES;i++) if(!devices[i].hc) {
        struct device d={.hc=hc,.speed=speed,.packet=8};
        struct q9_usb_setup setup={0,5,i+1,0,0};
        unsigned actual;
        if(control_transfer(&d,0,&setup,NULL,&actual)) return -1;
        pause_ms(0,2);
        devices[i]=d;
        *address=i+1;
        return 0;
    }
    return -1;
}
static int ep0_packet(void *ctx, unsigned address, unsigned size)
{
    (void)ctx;
    struct device *d=device(address);
    if(!d || (size!=8 && size!=16 && size!=32 && size!=64)) return -1;
    d->packet=size;
    return 0;
}
static int control(void *ctx, unsigned address, const struct q9_usb_setup *setup,
                   void *data, unsigned *actual)
{
    (void)ctx;
    struct device *d=device(address);
    return d && (!setup->length || data)?control_transfer(d,address,setup,data,actual):-1;
}
static int hub(void *ctx, unsigned address, unsigned count, unsigned think, unsigned multiple)
{
    (void)ctx;(void)count;(void)think;(void)multiple;
    /* Full-speed hubs need no split-transaction controller state. */
    return device(address)?0:-1;
}
static struct data_endpoint *find_endpoint(struct controller *hc, unsigned address, unsigned ep)
{
    for(unsigned i=0;i<ENDPOINTS;i++)
        if(hc->endpoints[i].device==address && hc->endpoints[i].endpoint==ep) return hc->endpoints+i;
    return NULL;
}
static int open_endpoint(unsigned address, uint8_t ep, uint16_t size, unsigned interval,
                         unsigned bulk)
{
    struct device *d = device(address);
    if (!d || !(ep & 15) || (ep & 0x70) || !size || size > (d->speed == Q9_USB_LOW ? 8 : 64) ||
        (bulk && d->speed != Q9_USB_FULL) || find_endpoint(d->hc, address, ep))
        return -1;
    struct controller *hc = d->hc;
    for (unsigned i = 0; i < ENDPOINTS; ++i) {
        struct data_endpoint *endpoint = &hc->endpoints[i];
        if (endpoint->device) continue;
        unsigned level = 0;
        while (level + 1 < LEVELS && (2U << level) <= interval) ++level;
        endpoint->device = address;
        endpoint->endpoint = ep;
        endpoint->size = size;
        endpoint->level = level;
        endpoint->bulk = bulk;
        endpoint->queue.element = TERMINATE;
        endpoint->queue.next = hc->interval[level].next;
        barrier();
        hc->interval[level].next = dma(&endpoint->queue) | LINK_QH;
        return 0;
    }
    return -1;
}

static int endpoint(void *ctx, unsigned address, uint8_t ep, uint16_t size, uint8_t interval)
{
    (void)ctx;
    if (!(ep & 0x80) || !interval) return -1;
    return open_endpoint(address, ep, size, interval, 0);
}

static int bulk_endpoint(void *ctx, unsigned address, uint8_t ep, uint16_t size)
{
    (void)ctx;
    if (size != 8 && size != 16 && size != 32 && size != 64) return -1;
    return open_endpoint(address, ep, size, 1, 1);
}

static void arm_packet(struct device *d, struct data_endpoint *endpoint)
{
    unsigned remaining = endpoint->length - endpoint->transferred;
    endpoint->chunk = remaining < endpoint->size ? remaining : endpoint->size;
    unsigned pid = endpoint->endpoint & 0x80 ? PID_IN : PID_OUT;
    if (pid == PID_OUT)
        memcpy(endpoint->packet, endpoint->buffer + endpoint->transferred, endpoint->chunk);
    arm(&endpoint->queue, &endpoint->td, endpoint->device, d->speed, endpoint->endpoint & 15,
        pid, endpoint->toggle, endpoint->packet, endpoint->chunk);
}

static int submit(void *ctx, unsigned address, uint8_t ep, void *buffer, unsigned length)
{
    (void)ctx;
    struct device *d = device(address);
    struct data_endpoint *endpoint = d ? find_endpoint(d->hc, address, ep) : NULL;
    if (!endpoint || endpoint->buffer || !buffer || !length || (!endpoint->bulk && length > endpoint->size))
        return -1;
    endpoint->buffer = buffer;
    endpoint->length = length;
    endpoint->transferred = 0;
    arm_packet(d, endpoint);
    return 0;
}

static int complete(void *ctx, unsigned address, uint8_t ep, unsigned *actual)
{
    (void)ctx;
    struct device *d = device(address);
    struct data_endpoint *endpoint = d ? find_endpoint(d->hc, address, ep) : NULL;
    if (!endpoint || !endpoint->buffer || !actual) return -1;
    uint32_t status = endpoint->td.status;
    if (status & ACTIVE) return 0; /* UHCI retries NAK on its next pass. */
    if (!(status & ERRORS) && endpoint->queue.element != TERMINATE) return 0;
    unsigned count = ((status & 0x7ffU) + 1) & 0x7ffU;
    if ((status & (ERRORS | NAK)) || count > endpoint->chunk ||
        (!(ep & 0x80) && count != endpoint->chunk)) {
        endpoint->queue.element = TERMINATE;
        endpoint->buffer = NULL;
        return -1;
    }
    barrier();
    if (ep & 0x80) memcpy(endpoint->buffer + endpoint->transferred, endpoint->packet, count);
    endpoint->transferred += count;
    endpoint->toggle ^= 1;
    if (count == endpoint->chunk && endpoint->transferred < endpoint->length) {
        arm_packet(d, endpoint);
        return 0;
    }
    *actual = endpoint->transferred;
    endpoint->buffer = NULL;
    return 1;
}

static int close_device(void *ctx, unsigned address)
{
    (void)ctx;
    struct device *d=device(address);
    if(!d) return -1;
    struct controller *hc=d->hc;
    for(unsigned i=0;i<ENDPOINTS;i++) if(hc->endpoints[i].device==address) {
        struct data_endpoint *h=hc->endpoints+i;
        volatile uint32_t *link=&hc->interval[h->level].next;
        for(unsigned n=0;n<ENDPOINTS;n++) {
            if(*link==(dma(&h->queue)|LINK_QH)) {
                *link=h->queue.next;
                h->queue.element=TERMINATE;
                break;
            }
            if(*link&TERMINATE) break;
            struct qh *next=(void *)(uintptr_t)(*link&~15U);
            if(next==&hc->control || (h->level && next==&hc->interval[h->level-1])) break;
            link=&next->next;
        }
    }
    barrier();
    pause_ms(0,2);
    for(unsigned i=0;i<ENDPOINTS;i++)
        if(hc->endpoints[i].device==address) memset(hc->endpoints+i,0,sizeof(hc->endpoints[i]));
    d->hc=NULL;
    return 0;
}

static int init_controller(struct controller *hc, unsigned pci, uint16_t io)
{
    uint16_t cmd=pci_config(pci+4);
    /* Prevent firmware's old frame list from doing DMA during takeover. */
    out16(0xcfc,(cmd|1U)&~4U);
    if((pci_config(pci+4)&5)!=1) return -1;
    (void)pci_config(pci+0xc0);
    out16(0xcfc,0x8f00); /* Clear legacy status and disable UHCI SMI. */
    out16(io+INTERRUPT,0);
    out16(io+COMMAND,0);
    if(wait16(io+STATUS,HALTED,HALTED,50)) return -1;
    out16(io+COMMAND,HOST_RESET);
    if(wait16(io+COMMAND,HOST_RESET,0,50)) return -1;
    out16(io+STATUS,0x1f);
    hc->control.next=hc->control.element=TERMINATE;
    for(unsigned i=0;i<LEVELS;i++) {
        hc->interval[i].next=dma(i?&hc->interval[i-1]:&hc->control)|LINK_QH;
        hc->interval[i].element=TERMINATE;
    }
    for(unsigned i=0;i<1024;i++) {
        unsigned level=0;
        while(level+1<LEVELS && !(i&((2U<<level)-1))) ++level;
        hc->frames[i]=dma(&hc->interval[level])|LINK_QH;
    }
    barrier();
    out32(io+FRAME_BASE,dma(hc->frames));
    out16(io+FRAME,0);
    (void)pci_config(pci+4);
    out16(0xcfc,cmd|5U);
    if((pci_config(pci+4)&5)!=5) return -1;
    out16(io+COMMAND,RUN|CONFIGURED|MAX_PACKET_64);
    if(wait16(io+STATUS,HALTED,0,50)) {
        out16(io+COMMAND,0);
        return -1;
    }
    hc->io=io;
    return 0;
}

/* The ESB2 EHCI controller shares its physical ports with UHCI. Release
 * the ports to the companion controllers before starting their schedules. */
static int release_ehci(unsigned pci)
{
    unsigned bar=pci_config(pci+16);
    if((bar&7) || !(bar&~15U)) return -1;
    unsigned command=pci_config(pci+4);
    out16(0xcfc,command|2U);
    if(!(pci_config(pci+4)&2)) return -1;
    volatile uint32_t *cap=(void *)(uintptr_t)(bar&~15U);
    unsigned offset=cap[0]&255, ext=(cap[2]>>8)&255;
    if(offset<0x10 || (offset&3)) return -1;
    for(unsigned n=0;n<32 && ext>=0x40 && !(ext&3);n++) {
        uint32_t entry=pci_config(pci+ext);
        if((entry&255)==1) {
            out32(0xcfc,entry|(1U<<24));
            if(entry&(1U<<16)) {
                uint32_t start=clock_ms(0);
                while(pci_config(pci+ext)&(1U<<16))
                    if(clock_ms(0)-start>=250) return -1;
            }
            (void)pci_config(pci+ext+4);
            out32(0xcfc,0xe0000000U); /* Disable USB legacy SMI. */
            break;
        }
        ext=(entry>>8)&255;
    }
    volatile uint32_t *op=cap+offset/4;
    op[2]=0;
    op[0]&=~1U;
    uint32_t start=clock_ms(0);
    while(!(op[1]&(1U<<12)))
        if(clock_ms(0)-start>=50) return -1;
    op[0]=2U;
    start=clock_ms(0);
    while(op[0]&2U)
        if(clock_ms(0)-start>=50) return -1;
    op[0x40/4]=0;
    (void)op[0x40/4];
    return 0;
}

int q9_pc_uhci_start(struct q9_usb_controller *interface, uint32_t (*millis)(void *),
                     void (*delay)(void *, unsigned))
{
    if(controller_count || (uintptr_t)(controllers+CONTROLLERS)-1>UINT32_MAX) return -1;
    clock_ms=millis;
    pause_ms=delay;
    unsigned saved=pci_port_read(0xcf8);
    /* Intel ESB2's EHCI and all four companions share bus 0, device 29. */
    unsigned esb2_ehci=(29U<<11)|(7U<<8);
    if(pci_config(esb2_ehci)==0x268c8086 && release_ehci(esb2_ehci)) {
        pci_select(saved);
        return -1;
    }
    for(unsigned slot=0;slot<32 && controller_count<CONTROLLERS;slot++) {
        unsigned base=slot<<11;
        if((pci_config(base)&65535)==65535) continue;
        unsigned functions=(pci_config(base+12)&0x800000)?8:1;
        for(unsigned fn=0;fn<functions && controller_count<CONTROLLERS;fn++) {
            unsigned pci=base|(fn<<8);
            if(pci_config(pci+8)>>8!=0x0c0300) continue;
            unsigned bar=pci_config(pci+0x20);
            if((bar&31)!=1 || (bar&~31U)==0 || bar>0xffe1U) continue;
            if(!init_controller(controllers+controller_count,pci,bar&~31U)) ++controller_count;
        }
    }
    pci_select(saved);
    if(!controller_count) return -1;
    *interface=(struct q9_usb_controller){
        .ports=ports,.port_status=port_status,.port_reset=port_reset,.open=open_device,
        .ep0_packet=ep0_packet,.control=control,.hub=hub,.endpoint=endpoint,
        .submit=submit,.complete=complete,.close=close_device,.millis=millis,.delay=delay,
        .bulk_endpoint=bulk_endpoint,.port_changed=port_changed
    };
    return 0;
}

int q9_pc_uhci_stop(void)
{
    for(unsigned i=0;i<controller_count;i++) out16(controllers[i].io+COMMAND,0);
    for(unsigned i=0;i<controller_count;i++)
        if(wait16(controllers[i].io+STATUS,HALTED,HALTED,50)) return -1;
    memset(devices,0,sizeof(devices));
    memset(controllers,0,sizeof(controllers));
    controller_count=0;
    return 0;
}
