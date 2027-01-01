/* Policy and lifetime management above a Bluetooth host stack. */
#ifndef Q9_BT_SERVICE_H
#define Q9_BT_SERVICE_H

#include "hog_input.h"

#define Q9_BT_PEERS 4
enum { Q9_BT_ID_CLASSIC = 2 };

/* Stable identity resolved by the host stack. A private over-the-air address
 * is not an identity and must never be used as the bond-store key. */
struct q9_bt_identity {
    uint8_t type;
    uint8_t address[6];
};

enum q9_bt_pair_kind {
    Q9_BT_JUST_WORKS,
    Q9_BT_DISPLAY_PASSKEY,  /* Show the passkey to type on the peer. */
    Q9_BT_ENTER_PASSKEY,    /* Enter a passkey shown by the peer into Q9. */
    Q9_BT_COMPARE_NUMBER
};

enum q9_bt_state {
    Q9_BT_EMPTY, Q9_BT_CONNECTING, Q9_BT_SECURING, Q9_BT_DISCOVERING, Q9_BT_SUBSCRIBING,
    Q9_BT_READY, Q9_BT_RETRY
};

struct q9_bt_backend {
    void *context;
    /* Commands are submitted from the service worker. Only enqueue callbacks;
     * do not call into the service synchronously from these operations. */
    int (*connect)(void *, uint32_t session, const struct q9_bt_identity *);
    int (*secure)(void *, uint32_t session, int new_pairing);
    int (*answer)(void *, uint32_t session, int accept, uint32_t passkey);
    int (*discover_hid)(void *, uint32_t session);
    /* Cancels a pending connect or disconnects a link. Abort must also
     * discard any new pairing material that was not committed. */
    void (*disconnect)(void *, uint32_t session);
    q9_hog_write write_gatt;
    /* Asynchronous alternative. Copy handles before returning, then report
     * completion only after every required CCCD write is confirmed. */
    int (*subscribe_hid)(void *, uint32_t session, const struct q9_hog_characteristics *);
    /* The backend owns keys and storage. Lookup returns 1 for a bond,
     * 0 for missing, or a negative error. Record authentication policy
     * with the key material so it also applies after a reboot. */
    int (*lookup_bond)(void *, const struct q9_bt_identity *, int *authenticated);
    int (*commit_bond)(void *, uint32_t session, const struct q9_bt_identity *, int authenticated);
    int (*forget_bond)(void *, const struct q9_bt_identity *);
    /* Enumerate the stored HID bonds in order. Return 1 for a record, 0
     * at the end, or a negative storage error. */
    int (*bond_at)(void *, unsigned index, struct q9_bt_identity *);
    /* Classic HID signals readiness after both HID channels and Boot Protocol
     * are established. It has no GATT characteristic subscriptions. */
    int direct_boot_reports;
};

struct q9_bt_peer {
    struct q9_hog_peer hid;
    struct q9_hog_characteristics pending_hid;
    struct q9_bt_identity identity;
    enum q9_bt_state state;
    uint32_t session, deadline;
    enum q9_bt_pair_kind challenge;
    uint32_t passkey;
    unsigned retry_shift;
    int remembered, require_authentication, awaiting_answer, consent;
};

struct q9_bt_service {
    struct q9_hid_input *input;
    struct q9_bt_backend host;
    uint32_t last_session;
    struct q9_bt_peer peers[Q9_BT_PEERS];
};

/* Call on one service worker, serialized with access to the input queue.
 * Use one monotonic millisecond clock for all calls. A host must not replace
 * an existing bond or initiate new pairing during a reconnect. */
int q9_bt_init(struct q9_bt_service *, struct q9_hid_input *, const struct q9_bt_backend *);
int q9_bt_pair(struct q9_bt_service *, const struct q9_bt_identity *, uint32_t now);
int q9_bt_reconnect(struct q9_bt_service *, const struct q9_bt_identity *, uint32_t now);
int q9_bt_restore(struct q9_bt_service *, uint32_t now);
int q9_bt_forget(struct q9_bt_service *, const struct q9_bt_identity *);
int q9_bt_pending(const struct q9_bt_service *, uint32_t session,
                  enum q9_bt_pair_kind *, uint32_t *passkey);
int q9_bt_reply(struct q9_bt_service *, uint32_t session, int accept, uint32_t passkey);

void q9_bt_connected(struct q9_bt_service *, uint32_t session, int status, uint32_t now);
void q9_bt_challenge(struct q9_bt_service *, uint32_t session, enum q9_bt_pair_kind,
                     uint32_t passkey, uint32_t now);
void q9_bt_secured(struct q9_bt_service *, uint32_t session, const struct q9_bt_identity *,
                   int encrypted, int bonded, int authenticated, uint32_t now);
void q9_bt_discovered(struct q9_bt_service *, uint32_t session,
                       const struct q9_hog_characteristics *);
void q9_bt_subscribed(struct q9_bt_service *, uint32_t session, int status);
void q9_bt_boot_ready(struct q9_bt_service *, uint32_t session,
                      uint16_t keyboard, uint16_t mouse);
void q9_bt_disconnected(struct q9_bt_service *, uint32_t session, uint32_t now);
int q9_bt_notification(struct q9_bt_service *, uint32_t session, uint16_t handle,
                       const uint8_t *data, size_t size, uint32_t now);
void q9_bt_poll(struct q9_bt_service *, uint32_t now);
void q9_bt_stop(struct q9_bt_service *);

#endif
