#ifndef Q9_BT_NIMBLE_HID_H
#define Q9_BT_NIMBLE_HID_H

#include "hog_input.h"

typedef void (*q9_bt_nimble_hid_done)(void *, uint32_t session, const struct q9_hog_characteristics *);

struct q9_bt_nimble_hid {
    q9_bt_nimble_hid_done done;
    void *context;
    struct q9_hog_characteristics handles;
    uint32_t session;
    uint16_t connection, first, last, previous, end[2];
    unsigned descriptor;
};

/* Run on the NimBLE worker after link security succeeds. Keep the request
 * alive until completion (including disconnect). The consumer copies its
 * result and queues it for the Q9 worker. NULL is a failed discovery. */
int q9_bt_nimble_discover_hid(struct q9_bt_nimble_hid *, uint16_t connection, uint32_t session,
                              q9_bt_nimble_hid_done, void *);

#endif
