#ifndef Q9_BT_NIMBLE_WORKER_H
#define Q9_BT_NIMBLE_WORKER_H

#include "nimble_bonds.h"
#include "nimble_hid.h"
#include "nimble_subscribe.h"

enum { Q9_BT_NIMBLE_EVENTS = 32 };

struct q9_bt_nimble_worker;
struct q9_bt_nimble_link {
    struct q9_bt_nimble_worker *worker;
    struct q9_bt_nimble_hid discovery;
    struct q9_bt_nimble_subscription subscription;
    struct q9_bt_identity requested, resolved;
    uint32_t session;
    uint16_t connection;
    uint8_t connecting, connected, pairing, provisional, cancelled, action, challenged, waiting_consent;
};

struct q9_bt_nimble_event {
    uint32_t session, passkey;
    struct q9_bt_identity identity;
    struct q9_hog_characteristics handles;
    int status;
    uint16_t attr;
    uint8_t type, kind, secured, bonded, authenticated, length, input[8];
};

struct q9_bt_nimble_worker {
    struct q9_bt_service service;
    struct q9_bt_bonds *store;
    struct q9_bt_nimble_link links[Q9_BT_PEERS];
    struct q9_bt_nimble_event events[Q9_BT_NIMBLE_EVENTS];
    void *random_context;
    int (*passkey)(void *, uint32_t *);
    unsigned read, count, failed;
    uint8_t address_type;
};

/* Start after NimBLE sync with its bonding-capable central enabled, a
 * volatile NimBLE store, and an opened protected journal. All calls run on
 * the same host worker. USB I/O continues separately. The passkey callback
 * supplies a uniform value from the platform CSPRNG in [0, 999999]. */
int q9_bt_nimble_worker_start(struct q9_bt_nimble_worker *, struct q9_hid_input *,
                              struct q9_bt_bonds *, uint8_t own_address_type,
                              int (*passkey)(void *, uint32_t *), void *, uint32_t now);
int q9_bt_nimble_worker_poll(struct q9_bt_nimble_worker *, uint32_t now);

#endif
