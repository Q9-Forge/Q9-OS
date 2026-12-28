#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/usb/xhci/xhci.h"
struct model {
 struct q9_xhci *controller;
 unsigned stall,disabled;
 uint32_t reg[0x3000/4],ms;unsigned int calls,live;
 int fail_after,halt_stuck,cnr_stuck,high_dma;
 struct { void *p;size_t n; } mem[32];
};
static uint32_t read32(void *ctx,unsigned int off) { struct model *s=ctx;assert(off<sizeof(s->reg));return s->reg[off/4]; }
/* Feed real completion events into the driver rather than completing the
 * request directly. One command is outstanding at a time. */
static void completion(struct q9_xhci *hc,unsigned code)
{
 uint32_t *event=(uint32_t *)hc->events.p+4*hc->dequeue;
 event[0]=(uint32_t)hc->command_address;
 event[1]=(uint32_t)(hc->command_address>>32);
 event[2]=code<<24;
 event[3]=(1U<<24)|(33U<<10)|hc->event_cycle;
}
static void write32(void *ctx,unsigned int off,uint32_t v) {
 struct model *s=ctx;assert(off<sizeof(s->reg));
 if(s->controller && off==0x2000) {
  struct q9_xhci *hc=s->controller;
  unsigned type=(((uint32_t *)hc->commands.mem.p)[4*hc->commands.enqueue-1]>>10)&63;
  if(type!=11 || !s->stall) completion(hc,1);
  return;
 }
 if(off==0x440 || off==0x450) {
  assert(off==0x440 && v==0x202);
  s->disabled++;
  if(s->stall==1) completion(s->controller,4);
  return;
 }
 if(off==0x40) {
  if(v&2) { s->reg[off/4]=0;s->reg[0x44/4]=1|(s->cnr_stuck?1U<<11:0); }
  else { s->reg[off/4]=v;if(v&1)s->reg[0x44/4]=0;else if(!s->halt_stuck)s->reg[0x44/4]=1; }
 } else if(off==0x44)s->reg[off/4]&=~v;
 else s->reg[off/4]=v;
}
static void *allocate(void *ctx,size_t size,size_t alignment,uint64_t *bus) {
 struct model *s=ctx;
 if((int)s->calls++==s->fail_after)return 0;
 void *p=aligned_alloc(alignment,(size+alignment-1)&~(alignment-1));assert(p);
 for(unsigned int i=0;i<32;i++)if(!s->mem[i].p) {
  s->mem[i].p=p;s->mem[i].n=size;s->live++;*bus=(s->high_dma?UINT64_C(0x100000000):0x10000000)+(uint64_t)i*0x100000;return p;
 }
 abort();
}
static void release(void *ctx,void *p,size_t n) {
 struct model *s=ctx;
 for(unsigned int i=0;i<32;i++)if(s->mem[i].p==p) { assert(s->mem[i].n==n);free(p);s->mem[i].p=0;s->live--;return; }
 abort();
}
static void sync_dma(void *ctx,void *p,size_t n,int direction) { (void)ctx;(void)p;(void)n;(void)direction; }
static uint32_t millis(void *ctx) { return ((struct model *)ctx)->ms; }
static void delay(void *ctx,unsigned int ms) { ((struct model *)ctx)->ms+=ms; }
static void init(struct model *s) {
 memset(s,0,sizeof(*s));s->fail_after=-1;s->reg[0]=0x01000040;s->reg[1]=(2U<<24)|8;
 s->reg[2]=2U<<27;s->reg[0x14/4]=0x2000;s->reg[0x18/4]=0x1000;s->reg[0x44/4]=1;s->reg[0x48/4]=1;
}
int main(void) {
 struct model m;struct q9_xhci *s=calloc(1,sizeof(*s));assert(s);struct q9_usb_controller hc;
 struct q9_xhci_platform platform={&m,read32,write32,allocate,release,sync_dma,millis,delay};
 for(int fail=0;fail<6;fail++) {
  init(&m);m.fail_after=fail;assert(q9_xhci_init(s,&platform,&hc)<0 && !m.live);
 }
 init(&m);assert(!q9_xhci_init(s,&platform,&hc) && m.live==6);
 m.halt_stuck=1;assert(q9_xhci_shutdown(s)<0 && m.live==6 && m.ms>=1000);
 m.halt_stuck=0;assert(!q9_xhci_shutdown(s) && !m.live);
 init(&m);m.cnr_stuck=1;assert(q9_xhci_init(s,&platform,&hc)<0 && !m.calls && m.ms>=1000);
 init(&m);m.reg[0x10/4]=0x100U<<16;m.reg[0x400/4]=1U|(1U<<16);
 assert(q9_xhci_init(s,&platform,&hc)<0 && !m.calls && m.ms>=1000);
 init(&m);m.high_dma=1;assert(q9_xhci_init(s,&platform,&hc)<0 && !m.live);
 init(&m);m.high_dma=1;m.reg[0x10/4]=1;assert(!q9_xhci_init(s,&platform,&hc));assert(!q9_xhci_shutdown(s) && !m.live);
 /* A stalled stick must not take a keyboard on another port offline. */
 for(unsigned mode=1;mode<=3;mode++) {
  init(&m);assert(!q9_xhci_init(s,&platform,&hc));
  m.controller=s;m.stall=mode;m.reg[0x440/4]=0x20e03;
  unsigned handle=0;
  assert(hc.open(s,0,1,mode==3?Q9_USB_SUPER:Q9_USB_HIGH,&handle)<0);
  assert(m.disabled==(mode!=3));
  if(mode==1) {
   assert(!s->broken && m.live==6);
   m.stall=0;
   assert(!hc.open(s,0,2,Q9_USB_LOW,&handle));
   assert(!hc.close(s,handle));
  } else assert(s->broken && m.live>6);
  assert(!q9_xhci_shutdown(s) && !m.live);
 }
 free(s);puts("PASS xHCI failures: allocation rollback, DMA width, BIOS/CNR deadlines and halt quarantine; ASan/UBSan");return 0;
}
