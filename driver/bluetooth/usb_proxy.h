/* Apple CSR Bluetooth modules can start as USB HID proxies. */
#ifndef Q9_BT_USB_PROXY_H
#define Q9_BT_USB_PROXY_H

#include "../usb/host/usb.h"

/* A mode change can disconnect the device before the control status stage.
 * A positive result means the request was attempted. Only USB re-enumeration
 * with an HCI interface confirms that the controller changed modes. */
static inline int q9_bt_usb_request_hci(const struct q9_usb_controller *hc,
                                        const struct q9_usb_device *device)
{
    if (device->active != 1 || device->vendor != 0x05ac || device->product != 0x1000)
        return 0;
    if (!hc->control || !device->handle)
        return -1;
    const struct q9_usb_setup request = {.type = 0x40};
    unsigned transferred = 0;
    (void)hc->control(hc->ctx, device->handle, &request, NULL, &transferred);
    return 1;
}

#endif
