/* Legacy USB HCI transport used by BLE controllers. */
#ifndef Q9_BT_USB_HCI_H
#define Q9_BT_USB_HCI_H

#include <stddef.h>
#include <stdint.h>

enum { Q9_BT_HCI_EVENT_MAX = 257, Q9_BT_HCI_ACL_MAX = 1028 };

struct q9_bt_usb_pipe {
    uint16_t packet;
    uint8_t address, interval;
};

struct q9_bt_usb_interface {
    struct q9_bt_usb_pipe event, acl_in, acl_out;
    uint8_t number;
};

/* Parse the current configuration before selecting alternate setting zero.
 * Returns 1 for a controller, 0 for an unrelated interface, -1 on error. */
int q9_bt_usb_hci_interface(struct q9_bt_usb_interface *, const uint8_t *, size_t, uint8_t);

/* Parse one interface and return the number of descriptor bytes consumed. */
int q9_bt_usb_hci_endpoints(struct q9_bt_usb_interface *, const uint8_t *, size_t);

struct q9_bt_usb_hci_io {
    void *context;
    /* Submit a class control OUT transfer. Copy or consume the data before
     * returning. Use an interface recipient for composite devices. */
    int (*command)(void *, uint8_t interface, const void *, size_t);
    /* Submit one asynchronous USB I/O request, buffer owned by transport. */
    int (*submit)(void *, uint8_t endpoint, void *, size_t);
    /* 0 pending, 1 complete, negative on failure. Must release buffer on
     * terminal completion. An unplug must quiesce I/O before reuse. */
    int (*complete)(void *, uint8_t endpoint, size_t *);
};

struct q9_bt_usb_hci_sink {
    void *context;
    /* Hand off a validated packet to the host worker. The bytes are borrowed
     * for this callback. Callbacks must not reenter the transport. */
    void (*event)(void *, const uint8_t *, size_t);
    void (*acl)(void *, const uint8_t *, size_t);
};

struct q9_bt_usb_hci {
    struct q9_bt_usb_hci_io io;
    struct q9_bt_usb_hci_sink sink;
    struct q9_bt_usb_interface interface;
    uint8_t event[Q9_BT_HCI_EVENT_MAX], in[Q9_BT_HCI_ACL_MAX], out[Q9_BT_HCI_ACL_MAX];
    size_t event_length, out_length;
    uint32_t lifetime; /* USB binding increments on every attachment. */
    unsigned event_pending, in_pending, failed;
};

/* The caller configures the selected USB interfaces before starting I/O.
 * Serialize calls on one worker. On error, quiesce the endpoints before
 * clearing the transport or releasing its buffers. */
int q9_bt_usb_hci_init(struct q9_bt_usb_hci *, const struct q9_bt_usb_interface *,
                       const struct q9_bt_usb_hci_io *, const struct q9_bt_usb_hci_sink *);
int q9_bt_usb_hci_poll(struct q9_bt_usb_hci *);
int q9_bt_usb_hci_command(struct q9_bt_usb_hci *, const uint8_t *, size_t);
/* Returns 1 while an ACL write is occupying the endpoint. */
int q9_bt_usb_hci_acl(struct q9_bt_usb_hci *, const uint8_t *, size_t);

#endif
