#ifndef Q9_BT_USB_REGISTER_H
#define Q9_BT_USB_REGISTER_H

#include "usb_host.h"

struct q9_bt_usb_registration {
    struct q9_bt_usb_hci transport;
    struct q9_bt_usb_host host;
    struct q9_bt_usb_hci_sink sink;
    unsigned ready;
    uint32_t lifetime;
};

/* Register before the first USB scan. Keep the registration alive until
 * USB shutdown has quiesced transfers. The host worker polls the transport
 * while ready is set and must serialize work with USB bus polling. */
int q9_bt_usb_register(struct q9_bt_usb_registration *, struct q9_usb_bus *,
                       const struct q9_bt_usb_hci_sink *);

#endif
