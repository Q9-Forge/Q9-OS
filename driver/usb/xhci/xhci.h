/* Pollable xHCI backend. Platform supplies MMIO, coherent DMA and time. */
#ifndef Q9_XHCI_H
#define Q9_XHCI_H
#include "../host/usb.h"
#define Q9_XHCI_SLOTS 32
#define Q9_XHCI_TRBS 64
#define Q9_XHCI_EVENTS 128
struct q9_xhci_platform {
 void *ctx;
 uint32_t (*read32)(void *,unsigned int);
 void (*write32)(void *,unsigned int,uint32_t);
 void *(*dma_allocate)(void *,size_t,size_t,uint64_t *);
 void (*dma_release)(void *,void *,size_t);
 void (*dma_sync)(void *,void *,size_t,int); /* 1: CPU->device, 0: device->CPU */
 uint32_t (*millis)(void *);
 void (*delay)(void *,unsigned int);
};
struct q9_xhci_mem { void *p;uint64_t bus;size_t size; };
struct q9_xhci_ring { struct q9_xhci_mem mem;unsigned int enqueue,cycle; };
struct q9_xhci_endpoint {
 struct q9_xhci_ring ring;struct q9_xhci_mem buffer;
 uint64_t last,first;unsigned int pending,done,actual,requested,code;
 void *destination;
};
struct q9_xhci_slot {
 unsigned int active,parent,port,root_port,speed,depth,route,contexts,tt,hub_ports;
 struct q9_xhci_mem input,output;
 struct q9_xhci_endpoint ep[32];
};
struct q9_xhci {
 struct q9_xhci_platform platform;
 unsigned int operational,runtime,doorbells,ports,slots,context_size,broken,started;
 struct q9_xhci_mem dcbaa,events,erst,scratch_list,scratch_pages;
 struct q9_xhci_ring commands;
 unsigned int dequeue,event_cycle,command_done,command_code,command_slot;
 uint64_t command_address;
 struct q9_xhci_slot slot[Q9_XHCI_SLOTS+1];
};
int q9_xhci_init(struct q9_xhci *,const struct q9_xhci_platform *,struct q9_usb_controller *);
/* On failure to halt, DMA storage is intentionally retained until hardware reset. */
int q9_xhci_shutdown(struct q9_xhci *);
void q9_xhci_poll(struct q9_xhci *);
#endif
