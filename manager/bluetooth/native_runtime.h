#ifndef Q9_BT_NATIVE_RUNTIME_H
#define Q9_BT_NATIVE_RUNTIME_H

#include "nimble_device.h"
#include "nimble_host.h"
#include "nimble_usb_worker.h"
#include "npl/runtime.h"

struct q9_bt_native_config {
    struct q9_nimble_runtime scheduler;
    struct q9a_driver_instance usb;
    struct q9_hid_input *input;
    struct q9_bt_bond_io journal;
    void *key_context;
    int (*open_key)(void *, struct q9_bt_bond_crypto *);
    void (*close_key)(void *);
    int (*passkey)(void *, uint32_t *);
};

struct q9_bt_native_runtime {
    struct q9_bt_native_config config;
    struct q9_bt_nimble_device device;
    struct q9_bt_nimble_host host;
    struct q9_bt_nimble_usb_worker usb;
    int usb_requested, usb_bound, usb_busy, usb_status;
};

/* Call during trusted platform initialization. The target schedules one
 * caller for each step function. Only the USB worker operates the USB bus;
 * the host worker may wait for HCI replies while the USB worker proceeds. */
int q9_bt_native_runtime_init(struct q9_bt_native_runtime *, const struct q9_bt_native_config *);
int q9_bt_native_runtime_control(struct q9_bt_native_runtime *, unsigned operation, unsigned argument);
void q9_bt_native_host_step(struct q9_bt_native_runtime *);
void q9_bt_native_usb_step(struct q9_bt_native_runtime *);

#endif
