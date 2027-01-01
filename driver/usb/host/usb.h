/* Q9 USB host bus interface. Controllers own DMA; the bus owns class state. */
#ifndef Q9_USB_HOST_H
#define Q9_USB_HOST_H
#include <stdint.h>
#include <stddef.h>
#include "../../input/hid.h"
#define Q9_USB_DEVICES 32
#define Q9_USB_INTERFACES 4
#define Q9_USB_CONFIG_MAX 1024
#define Q9_USB_PORTS 15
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
 /* Optional bulk endpoint configuration. Submit and complete accept either direction. */
 int (*bulk_endpoint)(void *,unsigned int,uint8_t,uint16_t);
 /* Optional latched change, including disconnect/reconnect between polls. */
 int (*port_changed)(void *,unsigned int);
};
/* Optional class client. Copy descriptor data during probe. Return 1 to
 * configure its function, 0 to skip it, or -1 to abort device setup.
 * Built-in classes can configure other interfaces of the same device.
 * Release is called after the controller slot is closed and DMA is quiesced. */
struct q9_usb_class {
 void *context;
 int (*probe)(void *,const struct q9_usb_controller *,unsigned int,const uint8_t *,const uint8_t *,size_t);
 int (*ready)(void *,unsigned int);
 void (*stop)(void *,unsigned int);
 void (*release)(void *,unsigned int);
};
struct q9_usb_keyboard {
 uint8_t interface,endpoint,report[8];
 unsigned int pending;
 struct q9_hid_keyboard input;
};
struct q9_usb_mouse {
 uint8_t interface,endpoint,report[8],length,pending;
 struct q9_hid_mouse input;
};
struct q9_usb_device {
 struct q9_usb_mouse mouse;
 unsigned int active,handle,parent,port,speed,hub_ports;
 uint16_t vendor,product;
 unsigned int claimed;
 unsigned int keyboards;struct q9_usb_keyboard keyboard[Q9_USB_INTERFACES];
};
struct q9_usb_bus {
 struct q9_usb_controller hc;
 struct q9_usb_class client;
 struct q9_usb_device devices[Q9_USB_DEVICES];
 struct q9_hid_input input;
 uint32_t next_scan;
 unsigned int polling, errors;
};
int q9_usb_init(struct q9_usb_bus *,const struct q9_usb_controller *);
int q9_usb_register_class(struct q9_usb_bus *, const struct q9_usb_class *);
void q9_usb_poll(struct q9_usb_bus *);
void q9_usb_shutdown(struct q9_usb_bus *);

static inline void q9_usb_mouse_attach(struct q9_usb_bus *bus, struct q9_usb_mouse *mouse)
{
    q9_hid_mouse_attach(&bus->input, &mouse->input);
}

static inline void q9_usb_mouse_detach(struct q9_usb_bus *bus, struct q9_usb_mouse *mouse)
{
    q9_hid_mouse_detach(&bus->input, &mouse->input);
}

static inline void q9_usb_mouse_report(struct q9_usb_bus *bus, struct q9_usb_mouse *mouse,
                                       const uint8_t *report, unsigned length)
{
    if (length < 3) { bus->errors++; return; }
    q9_hid_mouse_report(&bus->input, &mouse->input, report[0], report[1], report[2],
                        length >= 4 ? report[3] : 0);
}

static inline int64_t q9_usb_mouse_event(struct q9_usb_bus *bus)
{
    return q9_hid_mouse_event(&bus->input);
}

static inline int q9_usb_getchar(struct q9_usb_bus *bus)
{
    return q9_hid_getchar(&bus->input);
}

static inline void q9_usb_keyboard_report(struct q9_usb_bus *bus, struct q9_usb_keyboard *key,
                                          const uint8_t *report, unsigned length, uint32_t now)
{
    if (length != 8) { bus->errors++; return; }
    q9_hid_keyboard_report(&bus->input, &key->input, report, now);
}

static inline void q9_usb_keyboard_repeat(struct q9_usb_bus *bus, struct q9_usb_keyboard *key,
                                          uint32_t now)
{
    q9_hid_keyboard_repeat(&bus->input, &key->input, now);
}

static inline int q9_usb_keymap_set(struct q9_usb_bus *bus, const struct q9_keymap *map, size_t size)
{
    return q9_hid_keymap_set(&bus->input, map, size);
}

static inline int q9_usb_keymap_name(const struct q9_usb_bus *bus, char *name, size_t size)
{
    return q9_hid_keymap_name(&bus->input, name, size);
}
#endif
