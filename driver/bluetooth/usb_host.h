#ifndef Q9_BT_USB_HOST_H
#define Q9_BT_USB_HOST_H

#include "usb_hci.h"
#include "../usb/host/usb.h"

struct q9_bt_usb_host {
    const struct q9_usb_controller *controller;
    unsigned handle;
    int composite;
};

/* Configure endpoint contexts for a legacy Bluetooth USB interface.
 * The bus selects the USB configuration before issuing HCI transfers and
 * closes the device if setup fails or when the controller is removed. */
int q9_bt_usb_host_bind(struct q9_bt_usb_host *, const struct q9_bt_usb_interface *,
                       struct q9_bt_usb_hci_io *);

#endif
