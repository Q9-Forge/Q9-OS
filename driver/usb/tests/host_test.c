/*-------------------------------------------------------------------------------------------------
 * File:        host_test.c
 *
 * Description: Host test of the controller-independent USB bus core, the HID boot keyboard and the
 *              console binding (driver/usb/host): malformed descriptors, modifiers, key repeat
 *              with timer wrap, rollover, queue overflow, disconnect, and the read/write
 *              callbacks of the console binding. Built with ASan/UBSan by usb_host_test.py.
 * Owner:       bgp / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-01| 0.10| Initial version (branch feature/usb-host)                                | bgp
 * 26-12-11| 0.20| Taken over to main: the console binding is checked through its own      | cla
 *         |     | callbacks instead of the former scusb driver entry                       |
 * 26-12-29| 0.30| Loaded layouts: German record, AltGr, Caps Lock, shortcuts, reset         | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "driver/usb/host/usb.h"
#include "driver/usb/host/console.h"
#include "driver/video/winman/window.h"
#include "include/q9errno.h"
struct fake { unsigned int ms,connected,opens,closes,malformed; };
static unsigned int ports(void *p) { (void)p;return 1; }
static int status(void *p,unsigned int port,unsigned int *speed) { assert(port==1);*speed=Q9_USB_FULL;return ((struct fake *)p)->connected; }
static int reset(void *p,unsigned int port,unsigned int *speed) { (void)p;assert(port==1);*speed=Q9_USB_FULL;return 0; }
static int open_dev(void *p,unsigned int parent,unsigned int port,unsigned int speed,unsigned int *handle)
{ struct fake *f=p;assert(!parent && port==1 && speed==1);f->opens++;*handle=1;return 0; }
static int packet(void *p,unsigned int handle,unsigned int n) { (void)p;assert(handle==1 && n==8);return 0; }
static int control(void *p,unsigned int handle,const struct q9_usb_setup *setup,void *out,unsigned int *actual) {
 struct fake *f=p;assert(handle==1);*actual=0;
 uint8_t device[18]={18,1,0x10,1,0,0,0,8,0x34,0x12,0x78,0x56,0,1,0,0,0,1};
 uint8_t config[25]={9,2,25,0,1,1,0,0x80,50,9,4,0,0,1,3,1,1,0,7,5,0x81,3,8,0,10};
 if(setup->request==6) {
  unsigned int count;uint8_t *source;
  if(setup->value==0x100) { source=device;count=18;if(f->malformed==1)device[7]=7; }
  else {
   source=config;count=25;
   switch(f->malformed) {
   case 2:config[2]=1;config[3]=4;break; /* length 1025 */
   case 3:config[9]=0;break;case 4:config[9]=26;break;
   case 5:config[22]=7;break;case 6:count=24;break;
   case 7:config[24]=0;break;case 8:config[9]=8;break;
   default:break;
   }
  }
  if(count>setup->length)count=setup->length;
  memcpy(out,source,count);*actual=count;return 0;
 }
 return 0;
}
static int hub(void *p,unsigned int a,unsigned int b,unsigned int c,unsigned int d) { (void)p;(void)a;(void)b;(void)c;(void)d;return 0; }
static int endpoint(void *p,unsigned int h,uint8_t a,uint16_t n,uint8_t i) { (void)p;assert(h==1 && a==0x81 && n==8 && i==10);return 0; }
static int submit(void *p,unsigned int h,uint8_t a,void *b,unsigned int n) { (void)p;(void)b;assert(h==1 && a==0x81 && n==8);return 0; }
static int complete(void *p,unsigned int h,uint8_t a,unsigned int *n) { (void)p;(void)h;(void)a;(void)n;return 0; }
static int close_dev(void *p,unsigned int h) { struct fake *f=p;assert(h==1);f->closes++;return 0; }
static uint32_t millis(void *p) { return ((struct fake *)p)->ms; }
static void delay(void *p,unsigned int ms) { ((struct fake *)p)->ms+=ms; }
static void output(void *p,unsigned char c) { *(unsigned int *)p=c; }
static void report(struct q9_usb_bus *s,struct q9_usb_keyboard *k,uint8_t mods,uint8_t code,uint32_t now)
{ uint8_t r[8]={mods,0,code,0,0,0,0,0};q9_usb_keyboard_report(s,k,r,8,now); }
/* Press and release one key, then compare the queued bytes. */
static void typed(struct q9_usb_bus *s,struct q9_usb_keyboard *k,uint8_t mods,uint8_t code,const char *bytes,unsigned count)
{
 report(s,k,mods,code,0);
 for(unsigned i=0;i<count;i++) assert(q9_usb_getchar(s)==(unsigned char)bytes[i]);
 assert(q9_usb_getchar(s)==-1);
 report(s,k,0,0,0);
}
/* Install the German record built by tools/image/common/keymaps.py and check its keys. */
static void keymap_test(const char *path)
{
 struct q9_usb_bus bus={0};struct q9_usb_keyboard key={0};struct q9_keymap map;char name[Q9_KEYMAP_NAME];
 FILE *f=fopen(path,"rb");assert(f);
 assert(fread(&map,1,sizeof map,f)==sizeof map && fgetc(f)==EOF);fclose(f);
 assert(q9_usb_keymap_set(&bus,&map,sizeof map-1)==-Q9_ERR_PARAM);
 map.magic[0]='X';assert(q9_usb_keymap_set(&bus,&map,sizeof map)==-Q9_ERR_PARAM);map.magic[0]='Q';
 assert(!q9_usb_keymap_name(&bus,name,sizeof name) && !strcmp(name,"us"));
 typed(&bus,&key,0,50,"\\",1);
 assert(!q9_usb_keymap_set(&bus,&map,sizeof map));
 assert(!q9_usb_keymap_name(&bus,name,sizeof name) && !strcmp(name,"de"));
 typed(&bus,&key,0,28,"z",1);typed(&bus,&key,0,29,"y",1);typed(&bus,&key,2,28,"Z",1);
 typed(&bus,&key,0,4,"a",1);typed(&bus,&key,0x20,36,"/",1);typed(&bus,&key,2,31,"\"",1);
 typed(&bus,&key,0,56,"-",1);typed(&bus,&key,2,56,"_",1);typed(&bus,&key,0,48,"+",1);
 typed(&bus,&key,0,50,"#",1);typed(&bus,&key,0,100,"<",1);typed(&bus,&key,2,100,">",1);
 typed(&bus,&key,0x40,20,"@",1);typed(&bus,&key,0x40,36,"{",1);typed(&bus,&key,0x40,37,"[",1);
 typed(&bus,&key,0x40,38,"]",1);typed(&bus,&key,0x40,39,"}",1);typed(&bus,&key,0x40,45,"\\",1);
 typed(&bus,&key,0x40,48,"~",1);typed(&bus,&key,0x40,100,"|",1);
 typed(&bus,&key,0,52,"\303\244",2);typed(&bus,&key,2,51,"\303\226",2);typed(&bus,&key,0,47,"\303\274",2);
 typed(&bus,&key,0,45,"\303\237",2);typed(&bus,&key,2,32,"\302\247",2);typed(&bus,&key,2,53,"\302\260",2);
 typed(&bus,&key,0x40,31,"\302\262",2);typed(&bus,&key,0x40,16,"\302\265",2);typed(&bus,&key,0x40,8,"\342\202\254",3);
 typed(&bus,&key,0x40,51,"",0);                                      /* no character on this key */
 typed(&bus,&key,1,28,"\032",1);typed(&bus,&key,4,29,"\033y",2);   /* Ctrl-Z and Alt-Y by label */
 report(&bus,&key,0,57,0);report(&bus,&key,0,0,0);                   /* Caps Lock on */
 typed(&bus,&key,0,29,"Y",1);typed(&bus,&key,2,29,"y",1);typed(&bus,&key,0,30,"1",1);
 typed(&bus,&key,0,52,"\303\204",2);typed(&bus,&key,2,52,"\303\244",2);typed(&bus,&key,0,45,"\303\237",2);
 report(&bus,&key,0,57,0);report(&bus,&key,0,0,0);
 typed(&bus,&key,0,40,"\r",1);typed(&bus,&key,0,80,"\033[D",3);   /* fixed keys stay built in */
 /* A full queue takes a whole character or nothing. */
 bus.input.head=bus.input.tail=0;bus.input.dropped=0;
 for(unsigned i=0;i<Q9_HID_KEY_QUEUE-2;i++) { bus.input.queue[i]='x';bus.input.head++; }
 report(&bus,&key,0,52,0);report(&bus,&key,0,0,0);assert(bus.input.dropped==1 && bus.input.head==Q9_HID_KEY_QUEUE-2);
 bus.input.tail=1;report(&bus,&key,0,52,0);report(&bus,&key,0,0,0);assert(bus.input.dropped==1 && bus.input.head==0);
 bus.input.head=bus.input.tail=0;
 bus.input.window_keys=1;
 typed(&bus,&key,0x40,37,"[",1);                                     /* AltGr is no shortcut */
 report(&bus,&key,4,37,0);assert(q9_usb_getchar(&bus)==WM_80);report(&bus,&key,0,0,0);
 assert(!q9_usb_keymap_set(&bus,0,0));
 assert(!q9_usb_keymap_name(&bus,name,sizeof name) && !strcmp(name,"us"));
 bus.input.window_keys=0;typed(&bus,&key,0,28,"y",1);
 report(&bus,&key,0x40,37,0);assert(q9_usb_getchar(&bus)==27 && q9_usb_getchar(&bus)=='8');report(&bus,&key,0,0,0);
}
int main(int argc,char **argv) {
 assert(argc==2);keymap_test(argv[1]);
 struct q9_usb_bus bus={0};struct q9_usb_keyboard key={0};
 const struct {unsigned code;const char *bytes;} nav[]={
  {73,"\033[2~"},{74,"\033[H"},{76,"\033[3~"},{77,"\033[F"},{80,"\033[D"},
  {95,"\033[H"},{98,"\033[2~"},{99,"\033[3~"},{84,"/"},{87,"+"},{88,"\r"},
  {83,""},{95,"7"},{98,"0"},{99,"."},{83,""}};
 for(unsigned i=0;i<sizeof nav/sizeof *nav;i++) {
  report(&bus,&key,0,nav[i].code,0);
  for(const char *p=nav[i].bytes;*p;p++)assert(q9_usb_getchar(&bus)==*p);
  assert(q9_usb_getchar(&bus)==-1);
  report(&bus,&key,0,0,0);
 }
 report(&bus,&key,0,4,0);assert(q9_usb_getchar(&bus)=='a');
 report(&bus,&key,0,4,1);assert(q9_usb_getchar(&bus)==-1);
 q9_usb_keyboard_repeat(&bus,&key,499);assert(q9_usb_getchar(&bus)==-1);
 q9_usb_keyboard_repeat(&bus,&key,500);assert(q9_usb_getchar(&bus)=='a');
 report(&bus,&key,2,4,510);q9_usb_keyboard_repeat(&bus,&key,533);assert(q9_usb_getchar(&bus)=='A');
 report(&bus,&key,0,0,550);q9_usb_keyboard_repeat(&bus,&key,900);assert(q9_usb_getchar(&bus)==-1);
 report(&bus,&key,1,6,1000);assert(q9_usb_getchar(&bus)==3);report(&bus,&key,0,0,1001);
 report(&bus,&key,0,57,1002);report(&bus,&key,0,0,1003);report(&bus,&key,0,4,1004);assert(q9_usb_getchar(&bus)=='A');
 report(&bus,&key,0,0,1005);report(&bus,&key,2,4,1006);assert(q9_usb_getchar(&bus)=='a');report(&bus,&key,0,0,1007);
 key.input.locks=0;report(&bus,&key,4,4,1008);assert(q9_usb_getchar(&bus)==27 && q9_usb_getchar(&bus)=='a');report(&bus,&key,0,0,1009);
 report(&bus,&key,0,4,UINT32_MAX-100);assert(q9_usb_getchar(&bus)=='a');
 q9_usb_keyboard_repeat(&bus,&key,398);assert(q9_usb_getchar(&bus)==-1);
 q9_usb_keyboard_repeat(&bus,&key,399);assert(q9_usb_getchar(&bus)=='a');
 uint8_t rollover[8]={0,0,1,1,1,1,1,1};q9_usb_keyboard_report(&bus,&key,rollover,8,400);assert(key.input.repeat_key==4);
 report(&bus,&key,0,0,401);assert(!key.input.repeat_key);
 uint8_t duplicate[8]={0,0,4,4,4,0,0,0};q9_usb_keyboard_report(&bus,&key,duplicate,8,402);assert(q9_usb_getchar(&bus)=='a' && q9_usb_getchar(&bus)==-1);
 q9_usb_keyboard_report(&bus,&key,duplicate,7,403);assert(bus.errors==1);
 report(&bus,&key,0,0,404);
 for(unsigned int i=0;i<300;i++) { report(&bus,&key,0,4,i);report(&bus,&key,0,0,i); }
 assert(bus.input.dropped==45);while(q9_usb_getchar(&bus)>=0) { }
 for(unsigned int malformed=0;malformed<=8;malformed++) {
  struct fake f={.connected=1,.malformed=malformed};
  struct q9_usb_controller hc={.ctx=&f,.ports=ports,.port_status=status,.port_reset=reset,
   .open=open_dev,.ep0_packet=packet,.control=control,.hub=hub,.endpoint=endpoint,
   .submit=submit,.complete=complete,.close=close_dev,.millis=millis,.delay=delay};
  assert(!q9_usb_init(&bus,&hc));q9_usb_poll(&bus);
  if(malformed) { assert(bus.errors && !bus.devices[0].active && f.closes==1); }
  else {
   assert(bus.devices[0].active && bus.devices[0].keyboards==1 && !bus.errors);
   unsigned int last=0;struct q9_usb_console_binding bind={&bus,&last,output};struct q9_usb_console console;
   q9_usb_console_bind(&console,&bind,0x10000000);
   assert(console.magic==Q9_USB_CONSOLE_MAGIC && console.port==0x10000000 && console.context && console.read && console.write);
   report(&bus,&bus.devices[0].keyboard[0],0,4,0);assert(console.read(console.context)=='a');
   console.write(console.context,'x');assert(last=='x');
   f.connected=0;f.ms=201;q9_usb_poll(&bus);assert(!bus.devices[0].active && f.closes==1);
  }
  q9_usb_shutdown(&bus);assert(f.opens==1 && f.closes==1);
 }
 puts("PASS USB bus/HID/console: malformed descriptors, modifiers, repeat/wrap, rollover, overflow, disconnect and console binding, German layout; ASan/UBSan");return 0;
}
