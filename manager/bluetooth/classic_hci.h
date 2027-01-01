#ifndef Q9_BT_CLASSIC_HCI_H
#define Q9_BT_CLASSIC_HCI_H

#include "classic.h"

/* The transport sends standard HCI commands and ACL packets, without H4
 * packet tags. It copies each packet before returning and delivers incoming
 * packets on the serialized host worker. */
struct q9_classic_hci_transport {
    void *context;
    int (*command)(void *, const uint8_t *, size_t);
    int (*acl)(void *, const uint8_t *, size_t);
    int (*random_pin)(void *, uint32_t *);
    /* Optional IPC to the console when running the host in user state. */
    int (*keyboard)(void *, const uint8_t report[8]);
    int (*mouse)(void *, const uint8_t report[4]);
};

struct q9_classic_channel {
    uint16_t local, remote;
    uint8_t pending_connect, pending_config, configured, peer_configured;
};

enum { Q9_CLASSIC_DISCOVERED = 8 };

struct q9_classic_peripheral {
    uint8_t address[6], repetition_mode, devices;
    uint16_t clock_offset;
};

struct q9_classic_hci_link {
    struct q9_classic_channel channels[2];
    struct q9_bt_classic_key key;
    uint32_t session, pin;
    uint16_t handle;
    uint8_t peer[6], signal_id;
    unsigned state, has_handle, has_key, remembered, pin_accepted, encrypted, devices;
    uint8_t receive[676];
    size_t received, expected;
};

struct q9_classic_hci {
    struct q9_classic_hci_transport transport;
    struct q9_bt_classic *device;
    struct q9_classic_hci_link links[Q9_BT_PEERS];
    struct q9_classic_hci_link *paging;
    struct q9_classic_peripheral discovered[Q9_CLASSIC_DISCOVERED];
    unsigned running, inquiry_pending, discovered_count;
};

int q9_classic_hci_init(struct q9_classic_hci *, struct q9_bt_classic *,
                        const struct q9_classic_hci_transport *, struct q9_bt_classic_host *);
int q9_classic_hci_start(struct q9_classic_hci *);
int q9_classic_hci_ready(const struct q9_classic_hci *);
/* Discovery and result selection run on the host worker. Only an explicit
 * pairing request for one selected identity can begin authentication. */
int q9_classic_hci_inquire(struct q9_classic_hci *);
int q9_classic_hci_keyboard(const struct q9_classic_hci *, unsigned index, struct q9_bt_identity *);
int q9_classic_hci_peripheral(const struct q9_classic_hci *, unsigned index,
                             struct q9_bt_identity *, unsigned *devices);
unsigned q9_classic_hci_devices(struct q9_classic_hci *, uint32_t session);
void q9_classic_hci_stop(struct q9_classic_hci *);
void q9_classic_hci_event(struct q9_classic_hci *, const uint8_t *, size_t, uint32_t);
void q9_classic_hci_acl(struct q9_classic_hci *, const uint8_t *, size_t, uint32_t);

#endif
