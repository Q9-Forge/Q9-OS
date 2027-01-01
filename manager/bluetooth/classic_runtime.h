#ifndef Q9_BT_CLASSIC_RUNTIME_H
#define Q9_BT_CLASSIC_RUNTIME_H

#include "classic_device.h"
#include "classic_hci.h"
#include "../../driver/bluetooth/usb_hci.h"
#include "../../include/q9driver.h"

enum { Q9_CLASSIC_HCI_QUEUE = 8 };

struct q9_classic_hci_packet {
    size_t size;
    int acl;
    uint8_t bytes[Q9_BT_HCI_ACL_MAX];
};

struct q9_classic_packet_queue {
    struct q9_classic_hci_packet items[Q9_CLASSIC_HCI_QUEUE];
    unsigned head, count;
};

/* Bind the existing USB instance and a protected platform key provider.
 * The host worker owns filesystem and key operations. USB operations run
 * on a separate serialized worker, alongside ordinary USB enumeration. */
struct q9_bt_classic_runtime_config {
    struct q9a_driver_instance usb;
    struct q9_hid_input *input;
    struct q9_bt_bond_io journal;
    void *context, *key_context;
    uint32_t (*enter)(void *);
    void (*leave)(void *, uint32_t);
    uint32_t (*millis)(void *);
    int (*open_key)(void *, struct q9_bt_bond_crypto *);
    void (*close_key)(void *);
    int (*random_pin)(void *, uint32_t *);
};

struct q9_bt_classic_runtime {
    struct q9_bt_classic_runtime_config config;
    struct q9_bt_classic_device device;
    struct q9_classic_hci host;
    struct q9_classic_packet_queue tx, rx;
    uint32_t lifetime, deadline;
    int requested, bound, activated, status, in_usb, stopping;
};

int q9_bt_classic_runtime_init(struct q9_bt_classic_runtime *,
                               const struct q9_bt_classic_runtime_config *);
int q9_bt_classic_runtime_control(struct q9_bt_classic_runtime *, unsigned operation, unsigned argument);
void q9_bt_classic_runtime_host_step(struct q9_bt_classic_runtime *);
void q9_bt_classic_runtime_usb_step(struct q9_bt_classic_runtime *);

#endif
