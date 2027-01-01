/* Run Q9's real xHCI/bus code against QEMU's PCI controller, without a guest OS. */
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "driver/usb/xhci/xhci.h"
struct host {
 int qtest,qmp;unsigned char *ram;size_t cursor;uint32_t ms;uint64_t bar;
 struct { void *p;size_t n; } allocations[1024];unsigned int live;
};
static int connect_unix(const char *name) {
 int fd=socket(AF_UNIX,SOCK_STREAM,0);assert(fd>=0);struct sockaddr_un a={.sun_family=AF_UNIX};
 assert(strlen(name)<sizeof(a.sun_path));strcpy(a.sun_path,name);assert(!connect(fd,(struct sockaddr *)&a,sizeof(a)));return fd;
}
static void line(int fd,char *out,size_t cap) {
 size_t i=0;while(i+1<cap) { assert(read(fd,out+i,1)==1);if(out[i++]=='\n')break; }out[i]=0;
}
static uint64_t qt(struct host *s,const char *verb,uint64_t address,uint64_t value) {
 char command[128],reply[512];
 if(!strcmp(verb,"readl"))snprintf(command,sizeof(command),"%s 0x%llx\n",verb,(unsigned long long)address);
 else if(!strcmp(verb,"clock_step"))snprintf(command,sizeof(command),"%s %llu\n",verb,(unsigned long long)value);
 else snprintf(command,sizeof(command),"%s 0x%llx 0x%llx\n",verb,(unsigned long long)address,(unsigned long long)value);
 assert(write(s->qtest,command,strlen(command))==(ssize_t)strlen(command));line(s->qtest,reply,sizeof(reply));
 if(strncmp(reply,"OK",2)) { fprintf(stderr,"qtest: %s -> %s",command,reply);abort(); }
 return reply[2]==' '?strtoull(reply+3,0,0):0;
}
static uint32_t read32(void *ctx,unsigned int off) { struct host *s=ctx;return (uint32_t)qt(s,"readl",s->bar+off,0); }
static void write32(void *ctx,unsigned int off,uint32_t v) { struct host *s=ctx;(void)qt(s,"writel",s->bar+off,v); }
static void *allocate(void *ctx,size_t n,size_t alignment,uint64_t *bus) {
 struct host *s=ctx;s->cursor=(s->cursor+alignment-1)&~(alignment-1);assert(s->cursor+n<128*1024*1024);
 void *p=s->ram+s->cursor;*bus=0x40000000+s->cursor;s->cursor+=n;
 for(unsigned int i=0;i<1024;i++)if(!s->allocations[i].p) { s->allocations[i].p=p;s->allocations[i].n=n;s->live++;return p; }
 abort();
}
static void release(void *ctx,void *p,size_t n) {
 struct host *s=ctx;for(unsigned int i=0;i<1024;i++)if(s->allocations[i].p==p) {
  assert(n==s->allocations[i].n);s->allocations[i].p=0;s->live--;return;
 }
 abort();
}
static void sync_dma(void *ctx,void *p,size_t n,int write) { (void)ctx;(void)p;(void)n;(void)write;__sync_synchronize(); }
static uint32_t millis(void *ctx) { return ((struct host *)ctx)->ms; }
static void delay(void *ctx,unsigned int ms) { struct host *s=ctx;s->ms+=ms;usleep(ms*1000); }
static void qmp(struct host *s,const char *json) {
 char response[4096];assert(write(s->qmp,json,strlen(json))==(ssize_t)strlen(json));assert(write(s->qmp,"\n",1)==1);
 for(;;) { line(s->qmp,response,sizeof(response));if(strstr(response,"\"error\"")) { fprintf(stderr,"QMP: %s",response);abort(); }if(strstr(response,"\"return\""))return; }
}
static unsigned int devices(struct q9_usb_bus *s) { unsigned int n=0;for(unsigned int i=0;i<Q9_USB_DEVICES;i++)if(s->devices[i].active==1)n++;return n; }
static void pump(struct host *s,struct q9_usb_bus *bus,unsigned int ms) { for(unsigned int i=0;i<ms;i++) { delay(s,1);q9_usb_poll(bus); } }
/* Use read-only SCSI INQUIRY to exercise actual bulk OUT and IN TRBs. */
static void storage_bulk(struct q9_usb_controller *ops, unsigned slot)
{
 unsigned actual;
 uint8_t config[256]={0}, in=0, out=0;
 const struct q9_usb_setup read_config={0x80,6,0x200,0,sizeof(config)};
 assert(!ops->control(ops->ctx,slot,&read_config,config,&actual) && actual>=9);
 for(unsigned offset=0;offset+2<=actual;) {
  const uint8_t *d=config+offset;
  assert(d[0]>=2 && d[0]<=actual-offset);
  if(d[1]==5 && d[0]>=7 && (d[3]&3)==2) {
   assert(!ops->bulk_endpoint(ops->ctx,slot,d[2],d[4]|((unsigned)d[5]<<8)));
   if(d[2]&0x80) in=d[2]; else out=d[2];
  }
  offset+=d[0];
 }
 assert(in && out);
 const struct q9_usb_setup set_config={0,9,config[5],0,0};
 assert(!ops->control(ops->ctx,slot,&set_config,NULL,&actual));
 /* 31-byte command block wrapper, one INQUIRY request of 36 bytes. */
 uint8_t cbw[31]={0x55,0x53,0x42,0x43,0x41,0x42,0x43,0x44,36,0,0,0,0x80,0,6,0x12,0,0,0,36};
 uint8_t data[64]={0}, status[13]={0};
 uint8_t *buffers[]={cbw,data,status};
 unsigned lengths[]={sizeof(cbw),sizeof(data),sizeof(status)}, results[]={sizeof(cbw),36,sizeof(status)};
 uint8_t endpoints[]={out,in,in};
 for(unsigned step=0;step<3;step++) {
  assert(!ops->submit(ops->ctx,slot,endpoints[step],buffers[step],lengths[step]));
  int done=0;
  for(unsigned attempt=0;attempt<1000 && !done;attempt++) {
   done=ops->complete(ops->ctx,slot,endpoints[step],&actual);
   if(!done) ops->delay(ops->ctx,1);
  }
  assert(done==1 && actual==results[step]);
 }
 assert(!memcmp(status,"USBSABCD",8) && status[12]==0 && data[4]>=31);
 puts("PASS xHCI bulk OUT/IN and short completion");
}

int main(int argc,char **argv) {
 assert(argc==5);struct host host={.cursor=0x100000};
 host.qtest=connect_unix(argv[1]);host.qmp=connect_unix(argv[2]);char greeting[4096];line(host.qmp,greeting,sizeof(greeting));qmp(&host,"{\"execute\":\"qmp_capabilities\"}");qmp(&host,"{\"execute\":\"cont\"}");
 int fd=open(argv[3],O_RDWR);assert(fd>=0);host.ram=mmap(0,128*1024*1024,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);assert(host.ram!=MAP_FAILED);close(fd);
 uint64_t config=0;
 for(unsigned int d=0;d<32;d++) {
  uint64_t a=UINT64_C(0x4010000000)+(d<<15);uint32_t v=(uint32_t)qt(&host,"readl",a+8,0);
  if((v>>8)==0x0c0330) { config=a;break; }
 }
 assert(config);host.bar=0x10000000;
 qt(&host,"writel",config+0x10,host.bar|4);qt(&host,"writel",config+0x14,0);qt(&host,"writew",config+4,6);
 struct q9_xhci *hc=calloc(1,sizeof(*hc));struct q9_usb_bus *bus=calloc(1,sizeof(*bus));assert(hc && bus);
 struct q9_xhci_platform platform={&host,read32,write32,allocate,release,sync_dma,millis,delay};struct q9_usb_controller ops;
 int result=q9_xhci_init(hc,&platform,&ops);fprintf(stderr,"xhci init %d, ports %u\n",result,hc->ports);assert(!result);
 assert(!q9_usb_init(bus,&ops));q9_usb_poll(bus);
 unsigned int keyboards=0;for(unsigned int i=0;i<Q9_USB_DEVICES;i++)keyboards+=bus->devices[i].keyboards;
 fprintf(stderr,"enumerated %u devices, %u keyboards, errors %u\n",devices(bus),keyboards,bus->errors);assert(keyboards==1);
 if(strstr(argv[4],"-storage")) {
  /* A standalone drive should stay addressed but unconfigured. */
  assert(devices(bus)==(strncmp(argv[4],"hub",3)==0?4U:3U));
  struct q9_usb_device *disk=&bus->devices[0];
  assert(disk->active && !disk->keyboards && !disk->mouse.endpoint && !disk->hub_ports);
  struct q9_usb_setup get_config={0x80,8,0,0,1};
  unsigned actual=0;uint8_t value=255;
  assert(!ops.control(ops.ctx,disk->handle,&get_config,&value,&actual));
  assert(actual==1 && value==0);
  storage_bulk(&ops,disk->handle);
 }
 qmp(&host,"{\"execute\":\"send-key\",\"arguments\":{\"keys\":[{\"type\":\"qcode\",\"data\":\"a\"}],\"hold-time\":20}}");
 pump(&host,bus,50);assert(q9_usb_getchar(bus)=='a');assert(q9_usb_getchar(bus)==-1);
 qmp(&host,"{\"execute\":\"send-key\",\"arguments\":{\"keys\":[{\"type\":\"qcode\",\"data\":\"shift\"},{\"type\":\"qcode\",\"data\":\"b\"}],\"hold-time\":20}}");
 pump(&host,bus,50);assert(q9_usb_getchar(bus)=='B');
 assert(bus->input.mice && q9_usb_mouse_event(bus)>0);
 qmp(&host,"{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"rel\",\"data\":{\"axis\":\"x\",\"value\":17}},{\"type\":\"rel\",\"data\":{\"axis\":\"y\",\"value\":-9}},{\"type\":\"btn\",\"data\":{\"button\":\"left\",\"down\":true}}]}}");
 pump(&host,bus,50);
 int dx=0,dy=0,buttons=0;int64_t ev;
 while((ev=q9_usb_mouse_event(bus))>0) {dx+=(int8_t)(ev>>8);dy+=(int8_t)(ev>>16);buttons=ev&7;}
 assert(dx==17 && dy==-9 && buttons==1 && q9_usb_getchar(bus)==-1);
 if(strstr(argv[4],"-storage")) {
  qmp(&host,"{\"execute\":\"device_del\",\"arguments\":{\"id\":\"storage\"}}");
  pump(&host,bus,300);
  assert(!bus->devices[0].active && bus->input.mice && !hc->broken);
 }
 qmp(&host,"{\"execute\":\"device_del\",\"arguments\":{\"id\":\"mouse\"}}");pump(&host,bus,300);
 assert(!bus->input.mice && q9_usb_mouse_event(bus)==0);
 /* A routine hub status scan must not insert a millisecond sleep per port. */
 bus->next_scan=host.ms;
 unsigned before_scan=host.ms;
 q9_usb_poll(bus);
 fprintf(stderr,"steady USB scan: %u ms of explicit delays\n",host.ms-before_scan);
 assert(host.ms==before_scan);
 /* Short control replies and EP0 STALL recovery precede the wrap test. */
 struct q9_usb_device *kbd=0;for(unsigned int j=0;j<Q9_USB_DEVICES;j++)if(bus->devices[j].keyboards)kbd=bus->devices+j;
 assert(kbd);uint8_t short_buffer[64];unsigned int short_count=0;
 struct q9_usb_setup short_setup={0x80,6,0x100,0,64};
 assert(!ops.control(ops.ctx,kbd->handle,&short_setup,short_buffer,&short_count) && short_count==18);
 struct q9_usb_setup invalid_setup={0xc0,0xff,0,0,0};
 assert(ops.control(ops.ctx,kbd->handle,&invalid_setup,0,&short_count)<0 && !hc->broken);
 /* Exercise command and transfer ring wrap repeatedly through real enumeration. */
 for(unsigned int i=0;i<90;i++) {
  struct q9_usb_device *d=0;for(unsigned int j=0;j<Q9_USB_DEVICES;j++)if(bus->devices[j].keyboards)d=bus->devices+j;
  assert(d);uint8_t bytes[18];unsigned int n=0;struct q9_usb_setup setup={0x80,6,0x100,0,18};
  assert(!ops.control(ops.ctx,d->handle,&setup,bytes,&n) && n==18 && bytes[1]==1);
  assert(!ops.ep0_packet(ops.ctx,d->handle,bytes[7]));
 }
 qmp(&host,"{\"execute\":\"device_del\",\"arguments\":{\"id\":\"keyboard\"}}");pump(&host,bus,300);
 keyboards=0;for(unsigned int i=0;i<Q9_USB_DEVICES;i++)keyboards+=bus->devices[i].keyboards;
 assert(!keyboards);q9_usb_shutdown(bus);assert(!q9_xhci_shutdown(hc) && !host.live);
 printf("PASS real QEMU xHCI %s: enumeration, HID a/B, mouse motion and click, ring wrap, removal and DMA cleanup\n",argv[4]);
 free(bus);free(hc);munmap(host.ram,128*1024*1024);close(host.qtest);close(host.qmp);return 0;
}
