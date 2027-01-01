#ifndef Q9_BT_NIMBLE_USB_WORKER_H
#define Q9_BT_NIMBLE_USB_WORKER_H

#include "nimble_hci.h"
#include "../../include/q9driver.h"

enum { Q9_BT_USB_SEND_QUEUE = 4 };

struct q9_bt_nimble_usb_packet {
    size_t length;
    int command;
    uint8_t bytes[Q9_BT_HCI_ACL_MAX];
};

struct q9_bt_nimble_usb_worker {
    struct q9a_driver_instance usb;
    void *context;
    uint32_t (*lock)(void *);
    void (*unlock)(void *, uint32_t);
    struct q9_bt_nimble_usb_packet tx[Q9_BT_USB_SEND_QUEUE];
    uint32_t lifetime;
    unsigned head, count, failed;
};

/* Start/stop on the USB worker, with callbacks quiesced during stop.
 * Poll in the same serialized context as USB enumeration and removal.
 * The NimBLE host runs separately and queues copies of outbound packets. */
int q9_bt_nimble_usb_start(struct q9_bt_nimble_usb_worker *, struct q9a_driver_instance,
                           uint32_t (*)(void *), void (*)(void *, uint32_t), void *);
int q9_bt_nimble_usb_poll(struct q9_bt_nimble_usb_worker *);
void q9_bt_nimble_usb_stop(struct q9_bt_nimble_usb_worker *);

#endif
