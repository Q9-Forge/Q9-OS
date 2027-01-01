#ifndef Q9_BT_NIMBLE_DEVICE_H
#define Q9_BT_NIMBLE_DEVICE_H

#include "nimble_worker.h"
#include "device.h"

/* The platform must run step on the Bluetooth host worker, where waiting for
 * HCI replies is allowed. IOMan calls control on a separate execution path.
 * The protected key provider stays alive from open_key through close_key. */
struct q9_bt_nimble_platform {
    void *context;
    struct q9_hid_input *input;
    struct q9_bt_bond_io journal;
    uint8_t address_type;
    int (*open_key)(void *, struct q9_bt_bond_crypto *);
    void (*close_key)(void *);
    /* Returns zero on success, or a negative Q9 error. */
    int (*start_host)(void *);
    /* Services host events. Return 0 while syncing, 1 when synced, or a
     * negative Q9 error. Once synced, loss of sync is a device failure. */
    int (*poll_host)(void *);
    /* 1 while shutting down, 0 once all callbacks have drained. A failure
     * retains the session and key provider until shutdown can be verified. */
    int (*stop_host)(void *);
    int (*passkey)(void *, uint32_t *);
    uint32_t (*lock)(void *);
    void (*unlock)(void *, uint32_t);
};

struct q9_bt_nimble_device {
    struct q9_bt_nimble_platform platform;
    struct q9_bt_device_runtime runtime;
    struct q9_bt_nimble_worker worker;
};

int q9_bt_nimble_device_init(struct q9_bt_nimble_device *, const struct q9_bt_nimble_platform *);
int q9_bt_nimble_device_control(struct q9_bt_nimble_device *, unsigned operation, unsigned argument);
void q9_bt_nimble_device_step(struct q9_bt_nimble_device *, uint32_t now);

#endif
