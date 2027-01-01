#ifndef Q9_BT_CLASSIC_H
#define Q9_BT_CLASSIC_H

#include "bonds.h"

enum { Q9_BT_CLASSIC_KEY_SIZE = 16, Q9_BT_CLASSIC_KEYBOARD = 1, Q9_BT_CLASSIC_MOUSE = 2 };

struct q9_bt_classic_key {
    uint8_t type;
    uint8_t value[Q9_BT_CLASSIC_KEY_SIZE];
    uint8_t devices;
};

/* Bind an established BR/EDR host. Operations enqueue work and must not
 * deliver callbacks synchronously. Key arguments are borrowed for the call.
 * All callbacks run on the same worker as the shared Bluetooth service. */
struct q9_bt_classic_host {
    void *context;
    int (*connect)(void *, uint32_t session, const uint8_t address[6]);
    int (*secure)(void *, uint32_t session, const struct q9_bt_classic_key *remembered);
    int (*answer)(void *, uint32_t session, int accept, uint32_t passkey);
    int (*open_boot_hid)(void *, uint32_t session);
    void (*disconnect)(void *, uint32_t session);
};

struct q9_bt_classic_link {
    uint32_t session;
    struct q9_bt_identity peer;
    struct q9_bt_classic_key provisional;
    int pairing, securing, has_key;
};

struct q9_bt_classic {
    struct q9_bt_service service;
    struct q9_bt_classic_host host;
    struct q9_bt_bonds *store;
    struct q9_bt_classic_link links[Q9_BT_PEERS];
};

/* The caller opens the authenticated Classic journal before starting the
 * worker and keeps it open until q9_bt_classic_stop(). */
int q9_bt_classic_init(struct q9_bt_classic *, struct q9_hid_input *, struct q9_bt_bonds *,
                       const struct q9_bt_classic_host *);
void q9_bt_classic_stop(struct q9_bt_classic *);
int q9_bt_classic_saved_key(const struct q9_bt_classic *, const struct q9_bt_identity *,
                           struct q9_bt_classic_key *);

void q9_bt_classic_connected(struct q9_bt_classic *, uint32_t session, int status, uint32_t now);
void q9_bt_classic_challenge(struct q9_bt_classic *, uint32_t session,
                            enum q9_bt_pair_kind, uint32_t passkey, uint32_t now);
/* A new pairing supplies the authenticated key after encryption succeeds.
 * A reconnect must use its existing key and must never supply a replacement. */
void q9_bt_classic_secured(struct q9_bt_classic *, uint32_t session, const uint8_t address[6],
                          int encrypted, int authenticated, const struct q9_bt_classic_key *, uint32_t now);
/* Call after the HID Control and Interrupt channels are ready and the peer
 * has acknowledged Boot Protocol. Pass the discovered input capabilities. */
void q9_bt_classic_hid_ready(struct q9_bt_classic *, uint32_t session, unsigned devices);
void q9_bt_classic_disconnected(struct q9_bt_classic *, uint32_t session, uint32_t now);
int q9_bt_classic_input(struct q9_bt_classic *, uint32_t session, const uint8_t *, size_t, uint32_t now);

#endif
