/* Kernel-owned binding from a USB keyboard bus to the existing SCF byte ABI. */
#ifndef Q9_USB_CONSOLE_H
#define Q9_USB_CONSOLE_H
#include "usb.h"
#define Q9_USB_CONSOLE_MAGIC UINT64_C(0x5139555342484f31)
struct q9_usb_console {
 uint64_t magic;
 void *context;
 int (*read)(void *);
 void (*write)(void *,unsigned char);
 uint64_t port;
};
struct q9_usb_console_binding {
 struct q9_usb_bus *bus;
 void *output_context;
 void (*output)(void *,unsigned char);
};
void q9_usb_console_bind(struct q9_usb_console *,struct q9_usb_console_binding *,uint64_t);
#endif
