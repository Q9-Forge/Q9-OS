/* xHCI command/event rings, EP0 control, interrupt-IN and bulk endpoints. */
#include "xhci.h"
struct trb { uint64_t parameter;uint32_t status,control; };
_Static_assert(sizeof(struct trb)==16,"xHCI TRB layout");
static void zero(void *p,size_t n) { uint8_t *b=p;while(n--) *b++=0; }
static void copy(void *d,const void *s,size_t n) { uint8_t *a=d;const uint8_t *b=s;while(n--) *a++=*b++; }
static void barrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
static uint32_t rd(struct q9_xhci *s,unsigned int off) { return s->platform.read32(s->platform.ctx,off); }
static void wr(struct q9_xhci *s,unsigned int off,uint32_t v) { s->platform.write32(s->platform.ctx,off,v); }
static void wr64(struct q9_xhci *s,unsigned int off,uint64_t v) { wr(s,off,(uint32_t)v);wr(s,off+4,(uint32_t)(v>>32)); }
static uint32_t now(struct q9_xhci *s) { return s->platform.millis(s->platform.ctx); }
static void sync(struct q9_xhci *s,void *p,size_t n,int write) { s->platform.dma_sync(s->platform.ctx,p,n,write);barrier(); }
static int wait_mask(struct q9_xhci *s,unsigned int off,uint32_t mask,uint32_t value,unsigned int timeout)
{
 uint32_t start=now(s);
 do { if((rd(s,off)&mask)==value) return 0;s->platform.delay(s->platform.ctx,1); } while((uint32_t)(now(s)-start)<timeout);
 return -1;
}
static int allocate(struct q9_xhci *s,struct q9_xhci_mem *m,size_t size,size_t alignment)
{
 m->p=s->platform.dma_allocate(s->platform.ctx,size,alignment,&m->bus);m->size=size;
 if(!m->p) return -1;
 if(((uintptr_t)m->p&(alignment-1)) || (m->bus&(alignment-1)) || m->bus>UINT64_MAX-size) return -1;
 if(!(rd(s,0x10)&1) && (m->bus>UINT32_MAX || size-1>UINT32_MAX-m->bus)) return -1;
 zero(m->p,size);sync(s,m->p,size,1);return 0;
}
static void release(struct q9_xhci *s,struct q9_xhci_mem *m)
{ if(m->p) s->platform.dma_release(s->platform.ctx,m->p,m->size);zero(m,sizeof(*m)); }
static int ring_init(struct q9_xhci *s,struct q9_xhci_ring *r)
{
 if(allocate(s,&r->mem,Q9_XHCI_TRBS*sizeof(struct trb),64)) return -1;
 r->cycle=1;return 0;
}
static uint64_t enqueue(struct q9_xhci *s,struct q9_xhci_ring *r,uint64_t parameter,uint32_t status,uint32_t control)
{
 struct trb *ring=r->mem.p;
 if(r->enqueue==Q9_XHCI_TRBS-1) {
  struct trb *link=ring+r->enqueue;link->parameter=r->mem.bus;link->status=0;link->control=(6U<<10)|2U|r->cycle;
  sync(s,link,sizeof(*link),1);r->enqueue=0;r->cycle^=1;
 }
 unsigned int index=r->enqueue++;struct trb *t=ring+index;
 t->parameter=parameter;t->status=status;t->control=(control&~1U)|r->cycle;sync(s,t,sizeof(*t),1);
 return r->mem.bus+index*sizeof(*t);
}
void q9_xhci_poll(struct q9_xhci *s)
{
 if(s->broken || !s->started) return;
 struct trb *events=s->events.p;
 for(unsigned int budget=0;budget<Q9_XHCI_EVENTS;budget++) {
  struct trb *t=events+s->dequeue;sync(s,t,sizeof(*t),0);
  if((t->control&1)!=s->event_cycle) break;
  unsigned int type=(t->control>>10)&63,code=t->status>>24,slot=t->control>>24,endpoint=(t->control>>16)&31;
  if(type==33 && t->parameter==s->command_address) {
   s->command_code=code;s->command_slot=slot;s->command_done=1;
  } else if(type==32 && slot && slot<=s->slots && endpoint && s->slot[slot].active) {
   struct q9_xhci_endpoint *ep=&s->slot[slot].ep[endpoint];
   uint64_t address=t->parameter&~UINT64_C(15);
   /* One transfer per endpoint. An event must identify one of its live TRBs. */
   int belongs=ep->first<=ep->last?(address>=ep->first && address<=ep->last):
    (address>=ep->first || address<=ep->last);
   if(ep->pending && ep->ring.mem.p && address>=ep->ring.mem.bus && address<ep->ring.mem.bus+(Q9_XHCI_TRBS-1)*16 && belongs) {
    unsigned int residual=t->status&0xffffff;
    if(!(ep->done && ep->code==13 && code==1)) {
     ep->code=code;ep->actual=residual<=ep->requested?ep->requested-residual:0;ep->done=1;
    }
   }
  } else if(type==37) s->broken=1; /* host controller event */
  if(++s->dequeue==Q9_XHCI_EVENTS) { s->dequeue=0;s->event_cycle^=1; }
  wr64(s,s->runtime+0x38,s->events.bus+s->dequeue*16+8); /* ERDP/EHB */
 }
 wr(s,s->operational+4,rd(s,s->operational+4)&((1U<<3)|(1U<<4)));
}
static void wait_command(struct q9_xhci *s,uint32_t timeout)
{
 uint32_t start=now(s);
 while(!s->command_done && !s->broken && (uint32_t)(now(s)-start)<timeout) {
  q9_xhci_poll(s);
  if(!s->command_done) s->platform.delay(s->platform.ctx,1);
 }
}
static int command_raw(struct q9_xhci *s,uint32_t control,uint64_t parameter)
{
 if(s->broken) return -1;
 s->command_done=0;s->command_address=enqueue(s,&s->commands,parameter,0,control);
 barrier();wr(s,s->doorbells,0);
 wait_command(s,1000);
 if(s->command_done) return s->command_code==1?0:-1;

 /* Address Device can hang on a USB 2 device that never answers SET_ADDRESS.
  * Disable only its root port, preserving power and avoiding change bits.
  * Never disable an upstream hub for a downstream device. Even a late
  * success needs a fresh slot because the port is now disabled. */
 unsigned int slot=control>>24;
 if(!s->broken && ((control>>10)&63)==11 && slot && slot<=s->slots) {
  const struct q9_xhci_slot *d=&s->slot[slot];
  if(!d->parent && d->speed<=Q9_USB_HIGH && d->root_port && d->root_port<=s->ports) {
   unsigned off=s->operational+0x400+(d->root_port-1)*16;
   wr(s,off,(rd(s,off)&(1U<<9))|2);
   wait_command(s,500);
  }
 }
 /* No completion means DMA may still be live. Keep the rings quarantined. */
 if(!s->command_done) s->broken=1;
 return -1;
}
static int command(struct q9_xhci *s,unsigned int type,unsigned int slot,uint64_t parameter)
{ return command_raw(s,(type<<10)|(slot<<24),parameter); }
static void input_slot(struct q9_xhci *s,struct q9_xhci_slot *d)
{
 sync(s,d->output.p,d->output.size,0);zero(d->input.p,d->input.size);
 copy((uint8_t *)d->input.p+s->context_size,d->output.p,s->context_size);
 ((uint32_t *)d->input.p)[1]=1;
}
static int endpoint_allocate(struct q9_xhci *s,struct q9_xhci_endpoint *ep)
{
 return ring_init(s,&ep->ring) || allocate(s,&ep->buffer,4096,4096)?-1:0;
}
static void endpoint_release(struct q9_xhci *s,struct q9_xhci_endpoint *ep)
{ release(s,&ep->ring.mem);release(s,&ep->buffer);zero(ep,sizeof(*ep)); }
static unsigned int ports(void *ctx) { return ((struct q9_xhci *)ctx)->ports; }
static int port_status(void *ctx,unsigned int port,unsigned int *speed)
{
 struct q9_xhci *s=ctx;if(s->broken || !port || port>s->ports) return -1;
 uint32_t v=rd(s,s->operational+0x400+(port-1)*16);*speed=(v>>10)&15;return (v&1)!=0;
}
static int port_changed(void *ctx,unsigned int port)
{
 struct q9_xhci *s=ctx;
 if(s->broken || !port || port>s->ports) return 0;
 unsigned int off=s->operational+0x400+(port-1)*16;
 return (rd(s,off)&(1U<<17))!=0;
}
static int port_reset(void *ctx,unsigned int port,unsigned int *speed)
{
 struct q9_xhci *s=ctx;if(s->broken || !port || port>s->ports) return -1;
 unsigned int off=s->operational+0x400+(port-1)*16;uint32_t v=rd(s,off);
 if(!(v&1)) return -1;
 /* Preserve power; do not write PED or unrelated write-one-to-clear changes. */
 if(!(v&2)) wr(s,off,(v&(1U<<9))|(1U<<4));
 if(wait_mask(s,off,16,0,500)) return -1;
 v=rd(s,off);wr(s,off,(v&(1U<<9))|(v&0xfe0000));
 *speed=(v>>10)&15;return (v&3)==3 && *speed>=1 && *speed<=4?0:-1;
}
static int close_slot(void *ctx,unsigned int slot);
static int open_slot(void *ctx,unsigned int parent,unsigned int port,unsigned int speed,unsigned int *handle)
{
 struct q9_xhci *s=ctx;
 if(s->broken || speed<1 || speed>4 || !port || (parent && (parent>s->slots || !s->slot[parent].active || port>15 || s->slot[parent].depth>=5))) return -1;
 if(command(s,9,0,0)) return -1;
 unsigned int slot=s->command_slot;if(!slot || slot>s->slots || s->slot[slot].active) { s->broken=1;return -1; }
 struct q9_xhci_slot *d=&s->slot[slot];d->active=1;d->speed=speed;d->parent=parent;d->port=port;d->contexts=1;
 if(parent) {
  struct q9_xhci_slot *p=&s->slot[parent];d->depth=p->depth+1;d->root_port=p->root_port;d->route=p->route|(port<<((d->depth-1)*4));
  d->tt=(speed<=2 && p->speed==3)?parent|(port<<8):p->tt;
 } else d->root_port=port;
 if(allocate(s,&d->input,4096,4096) || allocate(s,&d->output,4096,4096) || endpoint_allocate(s,&d->ep[1])) goto bad;
 uint32_t *input=d->input.p;input[1]=3;
 uint32_t *slot_ctx=(void *)((uint8_t *)input+s->context_size);
 slot_ctx[0]=d->route|(speed<<20)|(1U<<27);slot_ctx[1]=d->root_port<<16;slot_ctx[2]=d->tt;
 uint32_t *ep=(void *)((uint8_t *)input+2*s->context_size);
 ep[1]=(3U<<1)|(4U<<3)|((speed==4?512U:speed==3?64U:8U)<<16);
 ep[2]=(uint32_t)d->ep[1].ring.mem.bus|1;ep[3]=(uint32_t)(d->ep[1].ring.mem.bus>>32);ep[4]=8;
 ((uint64_t *)s->dcbaa.p)[slot]=d->output.bus;sync(s,s->dcbaa.p,s->dcbaa.size,1);sync(s,input,d->input.size,1);
 if(command(s,11,slot,d->input.bus)) goto bad;
 *handle=slot;return 0;
bad:
 (void)close_slot(s,slot);return -1;
}
static int ep0_packet(void *ctx,unsigned int slot,unsigned int packet)
{
 struct q9_xhci *s=ctx;if(!slot || slot>s->slots || !s->slot[slot].active || packet>512 || !packet) return -1;
 struct q9_xhci_slot *d=&s->slot[slot];input_slot(s,d);
 ((uint32_t *)d->input.p)[1]=2;
 void *output=(uint8_t *)d->output.p+s->context_size;
 uint32_t *ep=(void *)((uint8_t *)d->input.p+2*s->context_size);copy(ep,output,s->context_size);
 ep[1]=(ep[1]&65535U)|(packet<<16);sync(s,d->input.p,d->input.size,1);
 return command(s,13,slot,d->input.bus);
}
static int finish(struct q9_xhci *s,struct q9_xhci_endpoint *ep,unsigned int *actual)
{
 if(!ep->done) return 0;
 ep->pending=0;*actual=ep->actual;
 if(ep->code!=1 && ep->code!=13) return -1;
 if(ep->destination && ep->actual) {
  sync(s,ep->buffer.p,ep->actual,0);
  copy(ep->destination,ep->buffer.p,ep->actual);
 }
 return 1;
}
static int control(void *ctx,unsigned int slot,const struct q9_usb_setup *setup,void *data,unsigned int *actual)
{
 struct q9_xhci *s=ctx;*actual=0;
 if(s->broken || !slot || slot>s->slots || !s->slot[slot].active || setup->length>4096 || (setup->length && !data)) return -1;
 struct q9_xhci_slot *d=s->slot+slot;struct q9_xhci_endpoint *ep=d->ep+1;
 if(ep->pending) return -1;
 unsigned int in=(setup->type&0x80)!=0;uint64_t raw=(uint64_t)setup->type|(uint64_t)setup->request<<8|(uint64_t)setup->value<<16|(uint64_t)setup->index<<32|(uint64_t)setup->length<<48;
 ep->pending=1;ep->done=0;ep->requested=setup->length;ep->destination=in?data:0;
 if(setup->length && !in) { copy(ep->buffer.p,data,setup->length);sync(s,ep->buffer.p,setup->length,1); }
 ep->first=enqueue(s,&ep->ring,raw,8,(2U<<10)|(1U<<6)|((setup->length?(in?3U:2U):0U)<<16));
 if(setup->length) enqueue(s,&ep->ring,ep->buffer.bus,setup->length,(3U<<10)|(in?(1U<<16)|(1U<<2):0));
 ep->last=enqueue(s,&ep->ring,0,0,(4U<<10)|(1U<<5)|((!setup->length || !in)?1U<<16:0));
 wr(s,s->doorbells+slot*4,1);uint32_t start=now(s);
 /* Hub port status runs on the input path. Most requests finish within
  * a few polls. Back off only for a slow device, never after completion. */
 for(unsigned spins=0;!ep->done && !s->broken && (uint32_t)(now(s)-start)<1000;spins++) {
  q9_xhci_poll(s);
  if(!ep->done && spins>=63) s->platform.delay(s->platform.ctx,1);
 }
 if(!ep->done) { s->broken=1;return -1; }
 int result=finish(s,ep,actual);
 if(result<0 && ep->code==6) {
  /* An optional class request may STALL EP0. Skip its remaining TD and
     reset the endpoint before accepting the next control request. */
  uint32_t target=(slot<<24)|(1U<<16);
  uint64_t dequeue=ep->ring.mem.bus+ep->ring.enqueue*16+ep->ring.cycle;
  if(command_raw(s,(14U<<10)|target,0) || command_raw(s,(16U<<10)|target,dequeue)) s->broken=1;
 }
 return result==1?0:-1;
}
static int hub(void *ctx,unsigned int slot,unsigned int count,unsigned int think,unsigned int multi)
{
 struct q9_xhci *s=ctx;if(!slot || slot>s->slots || !s->slot[slot].active || count>15) return -1;
 struct q9_xhci_slot *d=s->slot+slot;d->hub_ports=count;input_slot(s,d);
 uint32_t *slot_ctx=(void *)((uint8_t *)d->input.p+s->context_size);
 slot_ctx[0]|=(1U<<26)|(multi?1U<<25:0);slot_ctx[1]|=count<<24;slot_ctx[2]|=(think&3)<<16;
 sync(s,d->input.p,d->input.size,1);return command(s,12,slot,d->input.bus);
}
static unsigned int endpoint_id(uint8_t address)
{
 if((address&0x70) || !(address&15)) return 0;
 return (address&15)*2+((address&0x80)!=0);
}
static int configure_endpoint(void *ctx,unsigned int slot,uint8_t address,uint16_t packet,
                              uint8_t interval,int bulk)
{
 struct q9_xhci *s=ctx;unsigned int dci=endpoint_id(address);
 if(s->broken || !slot || slot>s->slots || !s->slot[slot].active || !dci || !packet || packet>1024) return -1;
 struct q9_xhci_slot *d=s->slot+slot;struct q9_xhci_endpoint *ep=d->ep+dci;
 unsigned int exponent=0,type=(address&0x80)?6:2;
 if(bulk) {
  if(d->speed==Q9_USB_LOW) return -1;
 } else {
  if(!(address&0x80) || !interval || (d->speed>=3 && interval>16)) return -1;
  type=7;
  if(d->speed>=3) exponent=interval-1;
  else {
   /* Low/full speed bInterval is expressed in frames. */
   exponent=3;
   while(exponent<10 && (1U<<(exponent-2))<=interval) exponent++;
  }
 }
 if(ep->ring.mem.p) return -1;
 if(endpoint_allocate(s,ep)) { endpoint_release(s,ep);return -1; }
 input_slot(s,d);((uint32_t *)d->input.p)[1]|=1U<<dci;
 unsigned int contexts=dci>d->contexts?dci:d->contexts;
 uint32_t *slot_ctx=(void *)((uint8_t *)d->input.p+s->context_size);slot_ctx[0]=(slot_ctx[0]&0x7ffffff)|(contexts<<27);
 uint32_t *context=(void *)((uint8_t *)d->input.p+(dci+1)*s->context_size);
 context[0]=exponent<<16;context[1]=(3U<<1)|(type<<3)|((uint32_t)packet<<16);
 context[2]=(uint32_t)ep->ring.mem.bus|1;context[3]=(uint32_t)(ep->ring.mem.bus>>32);
 context[4]=bulk?packet:8|((uint32_t)packet<<16);
 sync(s,d->input.p,d->input.size,1);
 if(command(s,12,slot,d->input.bus)) {
  if(!s->broken) endpoint_release(s,ep);
  return -1;
 }
 d->contexts=contexts;
 return 0;
}
static int endpoint(void *ctx,unsigned int slot,uint8_t address,uint16_t packet,uint8_t interval)
{ return configure_endpoint(ctx,slot,address,packet,interval,0); }
static int bulk_endpoint(void *ctx,unsigned int slot,uint8_t address,uint16_t packet)
{ return configure_endpoint(ctx,slot,address,packet,0,1); }
static int submit(void *ctx,unsigned int slot,uint8_t address,void *buffer,unsigned int count)
{
 struct q9_xhci *s=ctx;unsigned int dci=endpoint_id(address),in=address&0x80;
 if(s->broken || !slot || slot>s->slots || !s->slot[slot].active || !dci || count>4096 || !buffer || !count) return -1;
 struct q9_xhci_endpoint *ep=&s->slot[slot].ep[dci];if(!ep->ring.mem.p || ep->pending) return -1;
 ep->pending=1;ep->done=0;ep->requested=count;ep->destination=in?buffer:0;
 if(!in) { copy(ep->buffer.p,buffer,count);sync(s,ep->buffer.p,count,1); }
 ep->first=ep->last=enqueue(s,&ep->ring,ep->buffer.bus,count,(1U<<10)|(1U<<5)|(in?1U<<2:0));
 wr(s,s->doorbells+slot*4,dci);return 0;
}
static int complete(void *ctx,unsigned int slot,uint8_t address,unsigned int *actual)
{
 struct q9_xhci *s=ctx;unsigned int dci=endpoint_id(address);
 if(s->broken || !slot || slot>s->slots || !s->slot[slot].active || !dci) return -1;
 q9_xhci_poll(s);struct q9_xhci_endpoint *ep=&s->slot[slot].ep[dci];
 if(!ep->pending) return -1;return finish(s,ep,actual);
}
static void free_slot(struct q9_xhci *s,unsigned int slot)
{
 struct q9_xhci_slot *d=&s->slot[slot];
 for(unsigned int i=1;i<32;i++) endpoint_release(s,d->ep+i);
 release(s,&d->input);release(s,&d->output);zero(d,sizeof(*d));
}
static int close_slot(void *ctx,unsigned int slot)
{
 struct q9_xhci *s=ctx;if(!slot || slot>s->slots || !s->slot[slot].active) return -1;
 if(command(s,10,slot,0)) { s->broken=1;return -1; }
 ((uint64_t *)s->dcbaa.p)[slot]=0;sync(s,s->dcbaa.p,s->dcbaa.size,1);free_slot(s,slot);return 0;
}
static uint32_t millis(void *ctx) { return now(ctx); }
static void delay(void *ctx,unsigned int n) { struct q9_xhci *s=ctx;s->platform.delay(s->platform.ctx,n); }
int q9_xhci_shutdown(struct q9_xhci *s)
{
 if(s->started) {
  wr(s,s->operational,rd(s,s->operational)&~1U);
  if(wait_mask(s,s->operational+4,1,1,1000)) { s->broken=1;return -1; }
 }
 for(unsigned int i=1;i<=Q9_XHCI_SLOTS;i++) free_slot(s,i);
 release(s,&s->dcbaa);release(s,&s->events);release(s,&s->erst);release(s,&s->commands.mem);
 release(s,&s->scratch_list);release(s,&s->scratch_pages);s->started=0;s->broken=1;return 0;
}
int q9_xhci_init(struct q9_xhci *s,const struct q9_xhci_platform *p,struct q9_usb_controller *hc)
{
 if(!s || !p || !hc || !p->read32 || !p->write32 || !p->dma_allocate || !p->dma_release || !p->dma_sync || !p->millis || !p->delay) return -1;
 zero(s,sizeof(*s));s->platform=*p;
 uint32_t cap=rd(s,0);s->operational=cap&255;
 if(s->operational<0x20 || s->operational>0x100 || (cap>>16)<0x96 || rd(s,0)==UINT32_MAX) return -1;
 uint32_t hcs=rd(s,4),hcc=rd(s,0x10);s->ports=hcs>>24;s->slots=hcs&255;
 if(!s->ports || !s->slots) return -1;if(s->slots>Q9_XHCI_SLOTS) s->slots=Q9_XHCI_SLOTS;
 s->context_size=(hcc&4)?64:32;s->runtime=rd(s,0x18)&~31U;s->doorbells=rd(s,0x14)&~3U;
 if(s->runtime>0x100000 || s->doorbells>0x100000 || s->runtime<0x20 || s->doorbells<0x20) return -1;
 /* BIOS ownership handoff, with bounded traversal and wait. */
 unsigned int ext=hcc>>16;
 for(unsigned int budget=0;ext && budget<64;budget++) {
  unsigned int off=ext*4;if(off>0x10000) return -1;uint32_t v=rd(s,off);
  if((v&255)==1) { wr(s,off,v|(1U<<24));if(wait_mask(s,off,1U<<16,0,1000)) return -1; }
  unsigned int next=(v>>8)&255;if(!next) break;ext+=next;
  if(budget==63) return -1;
 }
 wr(s,s->operational,rd(s,s->operational)&~1U);
 if(wait_mask(s,s->operational+4,1,1,1000)) return -1;
 wr(s,s->operational,2);
 if(wait_mask(s,s->operational,2,0,1000) || wait_mask(s,s->operational+4,1U<<11,0,1000) || !(rd(s,s->operational+8)&1)) return -1;
 if(allocate(s,&s->dcbaa,(s->slots+1)*8,64) || allocate(s,&s->events,Q9_XHCI_EVENTS*16,64) ||
    allocate(s,&s->erst,16,64) || ring_init(s,&s->commands)) goto bad;
 uint32_t hcs2=rd(s,8);unsigned int scratch=((hcs2>>27)&31)|((hcs2>>16)&0x3e0);
 if(scratch>32) goto bad;
 if(scratch) {
  if(allocate(s,&s->scratch_list,scratch*8,64) || allocate(s,&s->scratch_pages,scratch*4096,4096)) goto bad;
  for(unsigned int i=0;i<scratch;i++) ((uint64_t *)s->scratch_list.p)[i]=s->scratch_pages.bus+i*4096;
  ((uint64_t *)s->dcbaa.p)[0]=s->scratch_list.bus;sync(s,s->scratch_list.p,s->scratch_list.size,1);
 }
 struct { uint64_t base;uint32_t size,reserved; } *segment=s->erst.p;
 segment->base=s->events.bus;segment->size=Q9_XHCI_EVENTS;sync(s,s->erst.p,s->erst.size,1);sync(s,s->dcbaa.p,s->dcbaa.size,1);
 wr64(s,s->operational+0x30,s->dcbaa.bus);wr64(s,s->operational+0x18,s->commands.mem.bus|1);wr(s,s->operational+0x38,s->slots);
 wr(s,s->runtime+0x28,1);wr64(s,s->runtime+0x30,s->erst.bus);wr64(s,s->runtime+0x38,s->events.bus);
 wr(s,s->runtime+0x20,0); /* polling initially; no unowned interrupt reaches Q9 */
 s->event_cycle=1;s->started=1;wr(s,s->operational,1);
 if(wait_mask(s,s->operational+4,1,0,1000)) goto bad;
 *hc=(struct q9_usb_controller){.ctx=s,.ports=ports,.port_status=port_status,
  .port_reset=port_reset,.open=open_slot,.ep0_packet=ep0_packet,.control=control,
  .hub=hub,.endpoint=endpoint,.submit=submit,.complete=complete,.close=close_slot,
  .millis=millis,.delay=delay,.bulk_endpoint=bulk_endpoint,.port_changed=port_changed};return 0;
bad:
 (void)q9_xhci_shutdown(s);return -1;
}
