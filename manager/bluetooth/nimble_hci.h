#ifndef Q9_BT_NIMBLE_HCI_H
#define Q9_BT_NIMBLE_HCI_H

#include "../../driver/bluetooth/usb_hci.h"

struct q9_bt_nimble_tx {
    void *context;
    /* Send through the controller worker. Copy packet bytes before
     * returning and report congestion as failure instead of dropping data.
     * The worker must run while the NimBLE thread waits for an HCI reply. */
    int (*command)(void *, const uint8_t *, size_t);
    int (*acl)(void *, const uint8_t *, size_t);
    void (*fault)(void *);
};

/* Bind the one NimBLE controller before starting the host. Call unbind
 * after both workers have stopped issuing transport callbacks. */
int q9_bt_nimble_hci_bind(const struct q9_bt_nimble_tx *, struct q9_bt_usb_hci_sink *);
void q9_bt_nimble_hci_unbind(void);

#endif
