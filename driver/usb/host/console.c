#include "console.h"
static int read_byte(void *ctx)
{
 struct q9_usb_console_binding *b=ctx;
 q9_usb_poll(b->bus);return q9_usb_getchar(b->bus);
}
static void write_byte(void *ctx,unsigned char c)
{ struct q9_usb_console_binding *b=ctx;b->output(b->output_context,c); }
void q9_usb_console_bind(struct q9_usb_console *console,struct q9_usb_console_binding *binding,uint64_t port)
{ *console=(struct q9_usb_console){Q9_USB_CONSOLE_MAGIC,binding,read_byte,write_byte,port}; }
