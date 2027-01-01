#ifndef Q9_BT_NIMBLE_SUBSCRIBE_H
#define Q9_BT_NIMBLE_SUBSCRIBE_H

#include "hog_input.h"

typedef void (*q9_bt_nimble_subscribed)(void *, uint32_t, int);

struct q9_bt_nimble_subscription {
    q9_bt_nimble_subscribed done;
    void *context;
    uint32_t session;
    uint16_t connection, handles[2];
    unsigned index;
};

/* Start on the NimBLE worker. Keep the request alive through the terminal
 * callback, including link failure. The callback queues the result for Q9. */
int q9_bt_nimble_subscribe(struct q9_bt_nimble_subscription *, uint16_t, uint32_t,
                           const struct q9_hog_characteristics *, q9_bt_nimble_subscribed, void *);

#endif
