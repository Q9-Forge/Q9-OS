#ifndef Q9_BT_NIMBLE_HOST_H
#define Q9_BT_NIMBLE_HOST_H

#include "host/ble_hs.h"

struct q9_bt_nimble_host {
    struct ble_hs_stop_listener stop_listener;
    int running, synced, stopping, stopped, stop_error, fault;
};

/* All calls belong to the host worker. The native build uses manual startup,
 * Secure Connections, and a RAM-only NimBLE store. Q9 owns persistence. */
int q9_bt_nimble_host_prepare(void);
int q9_bt_nimble_host_start(struct q9_bt_nimble_host *);
int q9_bt_nimble_host_poll(struct q9_bt_nimble_host *);
int q9_bt_nimble_host_stop(struct q9_bt_nimble_host *);

#endif
