/* Controller-independent enumeration, USB2 hubs and HID boot keyboards and mice. */
#include "usb.h"
static void zero(void *p,size_t n) { unsigned char *b=p;while(n--) *b++=0; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static int request(struct q9_usb_bus *s,unsigned int h,uint8_t type,uint8_t code,uint16_t value,uint16_t index,void *data,uint16_t size,unsigned int minimum)
{
 struct q9_usb_setup setup={type,code,value,index,size};unsigned int actual=0;
 int result=s->hc.control(s->hc.ctx,h,&setup,data,&actual);
 if(result || actual<minimum || actual>size) { s->errors++;return -1; }
 return (int)actual;
}
static int child(struct q9_usb_bus *s,unsigned int parent,unsigned int port)
{
 for(unsigned int i=0;i<Q9_USB_DEVICES;i++)
  if(s->devices[i].active && s->devices[i].parent==parent && s->devices[i].port==port) return (int)i;
 return -1;
}
static void remove_device(struct q9_usb_bus *s,unsigned int index)
{
 struct q9_usb_device *d=s->devices+index;
 for(unsigned int i=0;i<Q9_USB_DEVICES;i++) if(s->devices[i].active==1 && s->devices[i].parent==index+1) remove_device(s,i);
 if(d->mouse.endpoint) {
  d->mouse.endpoint=0;
  q9_usb_mouse_detach(s,&d->mouse);
 }
 if(d->claimed && d->active==1) s->client.stop(s->client.context,d->handle);
 if(s->hc.close(s->hc.ctx,d->handle)) { d->active=2;s->errors++; }
 else {
  if(d->claimed) s->client.release(s->client.context,d->handle);
  zero(d,sizeof(*d));
 }
}
static int configure(struct q9_usb_bus *s,struct q9_usb_device *d,const uint8_t *c,unsigned int length,int hub)
{
 struct q9_usb_mouse mouse={0};
 unsigned int eligible=0,interface=0;
 for(unsigned int offset=0;offset<length;) {
  if(length-offset<2 || c[offset]<2 || c[offset]>length-offset) return -1;
  unsigned int n=c[offset],type=c[offset+1];const uint8_t *v=c+offset;
  if(type==4) {
   if(n<9) return -1;
   eligible=!v[3] && v[5]==3 && v[6]==1 && (v[7]==1 || v[7]==2) ? v[7] : 0;interface=v[2];
   if(!v[3] && v[5]==9) hub=1;
  } else if(type==5) {
   if(n<7) return -1;
   if(eligible && (v[2]&0x80) && (v[3]&3)==3) {
    uint16_t packet=le16(v+4);
    if((v[2]&0x70) || !(v[2]&15) || packet>1024 || !v[6]) return -1;
    if(eligible==2) {
     if(packet>=3 && !mouse.endpoint) {
      if(s->hc.endpoint(s->hc.ctx,d->handle,v[2],packet,v[6])) return -1;
      mouse.interface=interface;mouse.endpoint=v[2];
      mouse.length=packet<8?packet:8;
     }
    } else {
     if(packet<8 || d->keyboards==Q9_USB_INTERFACES) return -1;
     struct q9_usb_keyboard *k=&d->keyboard[d->keyboards++];
     k->interface=(uint8_t)interface;k->endpoint=v[2];
     if(s->hc.endpoint(s->hc.ctx,d->handle,v[2],packet,v[6])) return -1;
    }
    eligible=0;
   }
  }
  offset+=n;
 }
 if(!hub && !d->keyboards && !mouse.endpoint && !d->claimed) return 0;
 if(request(s,d->handle,0,9,c[5],0,0,0,0)<0) return -1;
 for(unsigned int i=0;i<d->keyboards;i++) {
  struct q9_usb_keyboard *k=&d->keyboard[i];
  if(request(s,d->handle,0x21,11,0,k->interface,0,0,0)<0) return -1; /* boot protocol */
  /* SET_IDLE is optional; a STALL does not invalidate a boot keyboard. */
  (void)request(s,d->handle,0x21,10,0,k->interface,0,0,0);
 }
 /* Rejected mouse boot protocol must not disable a composite keyboard. */
 if(mouse.endpoint && request(s,d->handle,0x21,11,0,mouse.interface,0,0,0)>=0) {
  d->mouse=mouse;
  q9_usb_mouse_attach(s, &d->mouse);
 }
 return (int)hub;
}
static int enumerate(struct q9_usb_bus *s,unsigned int parent,unsigned int port,unsigned int speed)
{
 unsigned int i;for(i=0;i<Q9_USB_DEVICES && s->devices[i].active;i++) { }
 if(i==Q9_USB_DEVICES) { s->errors++;return -1; }
 struct q9_usb_device *d=s->devices+i;
 unsigned int parent_handle=parent?s->devices[parent-1].handle:0;
 if(s->hc.open(s->hc.ctx,parent_handle,port,speed,&d->handle)) { s->errors++;return -1; }
 d->active=1;d->parent=parent;d->port=port;d->speed=speed;
 uint8_t desc[18],configuration[Q9_USB_CONFIG_MAX];
 if(request(s,d->handle,0x80,6,0x100,0,desc,8,8)<0 || desc[0]!=18 || desc[1]!=1) goto bad;
 unsigned int packet=speed==Q9_USB_SUPER?(desc[7]==9?512:0):desc[7];
 if((packet!=8 && packet!=16 && packet!=32 && packet!=64 && packet!=512) ||
    (speed==Q9_USB_LOW && packet!=8) || (speed==Q9_USB_HIGH && packet!=64) ||
    s->hc.ep0_packet(s->hc.ctx,d->handle,packet)) goto bad;
 if(request(s,d->handle,0x80,6,0x100,0,desc,18,18)<0 || desc[0]!=18 || desc[1]!=1 || !desc[17]) goto bad;
 d->vendor=le16(desc+8);d->product=le16(desc+10);
 if(request(s,d->handle,0x80,6,0x200,0,configuration,9,9)<0 || configuration[0]!=9 || configuration[1]!=2) goto bad;
 unsigned int total=le16(configuration+2);
 if(total<9 || total>sizeof(configuration)) goto bad;
 if(request(s,d->handle,0x80,6,0x200,0,configuration,(uint16_t)total,total)<0 ||
    configuration[0]!=9 || configuration[1]!=2 || le16(configuration+2)!=total || !configuration[5]) goto bad;
 if(s->client.probe && desc[4]!=9) {
  int claimed=s->client.probe(s->client.context,&s->hc,d->handle,desc,configuration,total);
  if(claimed<0) goto bad;
  d->claimed=claimed!=0;
 }
 int hub=configure(s,d,configuration,total,desc[4]==9);if(hub<0) goto bad;
 if(d->claimed && s->client.ready(s->client.context,d->handle)) goto bad;
 if(hub) {
  uint8_t info[7];
  /* USB3 hubs need a different descriptor/port protocol, implemented separately. */
  if(speed==Q9_USB_SUPER || request(s,d->handle,0xa0,6,0x2900,0,info,7,7)<0 || info[0]<7 || info[1]!=0x29 || !info[2] || info[2]>Q9_USB_PORTS) goto bad;
  d->hub_ports=info[2];
  if(s->hc.hub(s->hc.ctx,d->handle,d->hub_ports,(le16(info+3)>>5)&3,desc[6]==2)) goto bad;
  for(unsigned int p=1;p<=d->hub_ports;p++) if(request(s,d->handle,0x23,3,8,(uint16_t)p,0,0,0)<0) goto bad;
  s->hc.delay(s->hc.ctx,(unsigned int)info[5]*2+20);
 }
 return 0;
bad:
 s->errors++;remove_device(s,i);return -1;
}
static void scan_ports(struct q9_usb_bus *s,unsigned int parent,unsigned int depth)
{
 if(depth>5) return;
 struct q9_usb_device *hub=parent?s->devices+parent-1:0;
 unsigned int count=hub?hub->hub_ports:s->hc.ports(s->hc.ctx);
 if(count>255) { s->errors++;return; }
 for(unsigned int port=1;port<=count;port++) {
  int existing=child(s,parent,port);unsigned int speed=0;int connected;
  if(!hub) {
   connected=s->hc.port_status(s->hc.ctx,port,&speed);
   if(connected>=0 && existing>=0 && s->hc.port_changed && s->hc.port_changed(s->hc.ctx,port)) {
    remove_device(s,(unsigned int)existing);existing=child(s,parent,port);
   }
  }
  else {
   uint8_t status[4];
   if(request(s,hub->handle,0xa3,0,0,(uint16_t)port,status,4,4)<0) continue;
   connected=(le16(status)&1)!=0;
   if(le16(status+2)&1) {
    if(existing>=0) { remove_device(s,(unsigned int)existing);existing=-1; }
    (void)request(s,hub->handle,0x23,1,16,(uint16_t)port,0,0,0);
   }
  }
  if(connected<0) { s->errors++;continue; }
  if(!connected) { if(existing>=0) remove_device(s,(unsigned int)existing);continue; }
  if(existing<0) {
   if(!hub) { if(s->hc.port_reset(s->hc.ctx,port,&speed)) { s->errors++;continue; } }
   else {
    uint8_t status[4]={0};unsigned int retry;int ready=0;
    if(request(s,hub->handle,0x23,3,4,(uint16_t)port,0,0,0)<0) continue;
    for(retry=0;retry<20;retry++) {
     s->hc.delay(s->hc.ctx,10);
     if(request(s,hub->handle,0xa3,0,0,(uint16_t)port,status,4,4)<0) break;
     if((le16(status)&3)==3 && !(le16(status)&16)) { ready=1;break; }
    }
    if(!ready) continue;
    speed=(le16(status)&(1U<<9))?Q9_USB_LOW:(le16(status)&(1U<<10))?Q9_USB_HIGH:Q9_USB_FULL;
    (void)request(s,hub->handle,0x23,1,20,(uint16_t)port,0,0,0);
   }
   s->hc.delay(s->hc.ctx,10); /* USB reset recovery before the first setup packet. */
   (void)enumerate(s,parent,port,speed);existing=child(s,parent,port);
  }
  if(existing>=0 && s->devices[existing].active==1 && s->devices[existing].hub_ports) scan_ports(s,(unsigned int)existing+1,depth+1);
 }
}
int q9_usb_init(struct q9_usb_bus *s,const struct q9_usb_controller *hc)
{
 if(!s || !hc || !hc->ports || !hc->port_status || !hc->port_reset || !hc->open || !hc->ep0_packet ||
    !hc->control || !hc->hub || !hc->endpoint || !hc->submit || !hc->complete || !hc->close || !hc->millis || !hc->delay) return -1;
 zero(s,sizeof(*s));s->hc=*hc;return 0;
}
int q9_usb_register_class(struct q9_usb_bus *s,const struct q9_usb_class *client)
{
 if(!s || !client || !client->probe || !client->ready || !client->stop || !client->release ||
    s->client.probe || s->polling) return -1;
 for(unsigned i=0;i<Q9_USB_DEVICES;i++) if(s->devices[i].active) return -1;
 s->client=*client;
 return 0;
}
void q9_usb_poll(struct q9_usb_bus *s)
{
 if(s->polling) return;
 s->polling=1;
 uint32_t now=s->hc.millis(s->hc.ctx);
 if((int32_t)(now-s->next_scan)>=0) { scan_ports(s,0,0);s->next_scan=s->hc.millis(s->hc.ctx)+100; }
 for(unsigned int i=0;i<Q9_USB_DEVICES;i++) if(s->devices[i].active==1) {
  struct q9_usb_device *d=s->devices+i;
  struct q9_usb_mouse *m=&d->mouse;
  if(m->endpoint) {
   if(m->pending) {
    unsigned actual=0;
    int rc=s->hc.complete(s->hc.ctx,d->handle,m->endpoint,&actual);
    if(rc) {
     m->pending=0;
     if(rc>0 && actual>=3 && actual<=m->length) {
      q9_usb_mouse_report(s,m,m->report,actual);
     } else s->errors++;
    }
   }
   if(!m->pending) {
    if(!s->hc.submit(s->hc.ctx,d->handle,m->endpoint,m->report,m->length)) m->pending=1;
    else s->errors++;
   }
  }
  for(unsigned int j=0;j<d->keyboards;j++) {
   struct q9_usb_keyboard *k=d->keyboard+j;
   if(k->pending) {
    unsigned int actual=0;int n=s->hc.complete(s->hc.ctx,d->handle,k->endpoint,&actual);
    if(n) {
     k->pending=0;
     if(n>0) q9_usb_keyboard_report(s,k,k->report,actual,now);else { s->errors++;k->input.repeat_key=0; }
    }
   }
   if(!k->pending) {
    if(!s->hc.submit(s->hc.ctx,d->handle,k->endpoint,k->report,sizeof(k->report))) k->pending=1;
    else s->errors++;
   }
   q9_usb_keyboard_repeat(s,k,now);
  }
 }
 s->polling=0;
}
void q9_usb_shutdown(struct q9_usb_bus *s)
{
 for(unsigned int i=0;i<Q9_USB_DEVICES;i++) if(s->devices[i].active==1 && !s->devices[i].parent) remove_device(s,i);
 s->input.head=s->input.tail=0;
}
