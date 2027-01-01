#ifndef Q9_BT_USB_PORT_H
#define Q9_BT_USB_PORT_H

#include "usb_hci.h"

enum { Q9_BT_USB_BIND, Q9_BT_USB_UNBIND, Q9_BT_USB_QUERY, Q9_BT_USB_ACTIVATE_PROXY,
       Q9_BT_USB_KEYBOARD, Q9_BT_USB_RELEASE_KEYS, Q9_BT_USB_MOUSE, Q9_BT_USB_RELEASE_MOUSE };

struct q9_bt_usb_port {
    struct q9_bt_usb_hci_sink client;
};

static inline void q9_bt_usb_port_event(void *context, const uint8_t *data, size_t size)
{
    struct q9_bt_usb_port *port = context;
    if (port->client.event) port->client.event(port->client.context, data, size);
}

static inline void q9_bt_usb_port_acl(void *context, const uint8_t *data, size_t size)
{
    struct q9_bt_usb_port *port = context;
    if (port->client.acl) port->client.acl(port->client.context, data, size);
}

/* Private trusted driver API. The caller serializes binding and use with
 * USB polling and must query again after a disconnect or reset. Never
 * expose these pointers through user-mode path status or IOMan requests. */
static inline int q9_bt_usb_port_control(struct q9_bt_usb_port *port, struct q9_bt_usb_hci *controller,
                                         uintptr_t operation, uintptr_t argument)
{
    switch (operation) {
    case Q9_BT_USB_BIND: {
        const struct q9_bt_usb_hci_sink *sink = (const void *)argument;
        if (!sink || !sink->event || !sink->acl || port->client.event) return -1;
        port->client = *sink;
        return 0;
    }
    case Q9_BT_USB_UNBIND:
        port->client = (struct q9_bt_usb_hci_sink){0};
        return 0;
    case Q9_BT_USB_QUERY:
        if (!argument) return -1;
        *(struct q9_bt_usb_hci **)argument = port->client.event ? controller : NULL;
        return 0;
    default:
        return -1;
    }
}

#endif
