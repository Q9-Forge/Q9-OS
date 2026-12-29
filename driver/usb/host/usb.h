/* Q9 USB host bus interface. Controllers own DMA; the bus owns class state. */
#ifndef Q9_USB_HOST_H
#define Q9_USB_HOST_H
#include <stdint.h>
#include <stddef.h>
#include "../../../include/q9keymap.h"
#define Q9_USB_DEVICES 32
#define Q9_USB_INTERFACES 4
#define Q9_USB_CONFIG_MAX 1024
#define Q9_USB_PORTS 15
#define Q9_USB_QUEUE 256
#define Q9_USB_FULL 1
#define Q9_USB_LOW 2
#define Q9_USB_HIGH 3
#define Q9_USB_SUPER 4
struct q9_usb_setup { uint8_t type,request;uint16_t value,index,length; };
struct q9_usb_controller {
 void *ctx;
 unsigned int (*ports)(void *);
 int (*port_status)(void *,unsigned int,unsigned int *);
 int (*port_reset)(void *,unsigned int,unsigned int *);
 int (*open)(void *,unsigned int,unsigned int,unsigned int,unsigned int *);
 int (*ep0_packet)(void *,unsigned int,unsigned int);
 int (*control)(void *,unsigned int,const struct q9_usb_setup *,void *,unsigned int *);
 int (*hub)(void *,unsigned int,unsigned int,unsigned int,unsigned int);
 int (*endpoint)(void *,unsigned int,uint8_t,uint16_t,uint8_t);
 int (*submit)(void *,unsigned int,uint8_t,void *,unsigned int);
 int (*complete)(void *,unsigned int,uint8_t,unsigned int *);
 int (*close)(void *,unsigned int);
 uint32_t (*millis)(void *);
 void (*delay)(void *,unsigned int);
};
struct q9_usb_keyboard {
 uint8_t interface,endpoint,previous[8],report[8],repeat_key,modifiers,locks;
 unsigned int pending;uint32_t repeat_at;
};
struct q9_usb_mouse {
 uint8_t interface,endpoint,report[8],length,pending,buttons;
};
struct q9_usb_device {
 struct q9_usb_mouse mouse;
 unsigned int active,handle,parent,port,speed,hub_ports;
 uint16_t vendor,product;
 unsigned int keyboards;struct q9_usb_keyboard keyboard[Q9_USB_INTERFACES];
};
struct q9_usb_bus {
 struct q9_usb_controller hc;
 struct q9_usb_device devices[Q9_USB_DEVICES];
 unsigned window_keys;uint16_t queue[Q9_USB_QUEUE];unsigned int head,tail,dropped;
 uint64_t motion[32];
 unsigned motion_in,motion_out,mice;
 uint32_t next_scan;unsigned int polling,errors;
 /* Loaded layout for letter, digit and punctuation keys; US when keymap_loaded is zero. */
 struct q9_keymap keymap;unsigned keymap_loaded;
};
int q9_usb_init(struct q9_usb_bus *,const struct q9_usb_controller *);
void q9_usb_poll(struct q9_usb_bus *);
/* -1 empty, 0 disconnected, otherwise bit 32 plus buttons, dx, dy, wheel (low byte first). */
void q9_usb_mouse_attach(struct q9_usb_bus *);
void q9_usb_mouse_detach(struct q9_usb_bus *,struct q9_usb_mouse *);
void q9_usb_mouse_report(struct q9_usb_bus *,struct q9_usb_mouse *,const uint8_t *,unsigned);
int64_t q9_usb_mouse_event(struct q9_usb_bus *);
int q9_usb_getchar(struct q9_usb_bus *);
void q9_usb_shutdown(struct q9_usb_bus *);
/* Boot-protocol keyboard reports; also used by the controller-independent tests. */
void q9_usb_keyboard_report(struct q9_usb_bus *,struct q9_usb_keyboard *,const uint8_t [8],unsigned int,uint32_t);
void q9_usb_keyboard_repeat(struct q9_usb_bus *,struct q9_usb_keyboard *,uint32_t);
/* Install a layout (null restores US) and report its name (NUL padded, Q9_KEYMAP_NAME bytes). */
int q9_usb_keymap_set(struct q9_usb_bus *,const struct q9_keymap *,size_t);
int q9_usb_keymap_name(const struct q9_usb_bus *,char *,size_t);
#endif
