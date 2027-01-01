#ifndef Q9_BT_DEVICE_RUNTIME_H
#define Q9_BT_DEVICE_RUNTIME_H

#include "bonds.h"
#include "../../include/q9bluetooth.h"

/* IOMan calls control. A serialized host worker calls step and owns the
 * protected key session, protocol state, and storage operations. */
struct q9_bt_device_platform {
    void *context, *protocol;
    struct q9_bt_bond_io journal;
    int (*open_key)(void *, struct q9_bt_bond_crypto *);
    void (*close_key)(void *);
    int (*start_host)(void *);
    /* Return 0 while starting, 1 when ready, or a negative Q9 error. */
    int (*poll_host)(void *);
    /* Return 0 after all callbacks have drained. Retain the session while
     * shutdown is pending or unsuccessful. */
    int (*stop_host)(void *);
    int (*start_protocol)(void *, struct q9_bt_bonds *, uint32_t);
    int (*poll_protocol)(void *, uint32_t);
    void (*stop_protocol)(void *);
    uint32_t (*lock)(void *);
    void (*unlock)(void *, uint32_t);
};

struct q9_bt_device_runtime {
    struct q9_bt_device_platform platform;
    struct q9_bt_bonds bonds;
    unsigned claimed, busy, key_open, host_started, worker_started, failed;
    int status;
};

int q9_bt_device_runtime_init(struct q9_bt_device_runtime *, const struct q9_bt_device_platform *);
int q9_bt_device_runtime_control(struct q9_bt_device_runtime *, unsigned operation, unsigned argument);
void q9_bt_device_runtime_step(struct q9_bt_device_runtime *, uint32_t now);

#endif
