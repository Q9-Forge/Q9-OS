#ifndef Q9_BT_HCI_PATH_H
#define Q9_BT_HCI_PATH_H

#include "q9bluetooth.h"
#include "q9driver.h"
#include "../../driver/bluetooth/usb_hci.h"

enum { Q9_BT_PATH_QUEUE = 4 };

struct q9_bt_hci_path {
    struct q9a_driver_instance usb;
    struct {
        size_t size;
        uint8_t bytes[Q9_BT_FRAME_SIZE];
    } queue[Q9_BT_PATH_QUEUE];
    uint32_t lifetime;
    unsigned head, count, active, activated, ready_sent, failed, command_credits;
};

int q9_bt_hci_path_start(struct q9_bt_hci_path *, const struct q9a_driver_instance *);
int q9_bt_hci_path_read(struct q9_bt_hci_path *, uint8_t *, size_t);
int q9_bt_hci_path_write(struct q9_bt_hci_path *, const uint8_t *, size_t);
void q9_bt_hci_path_stop(struct q9_bt_hci_path *);

#endif
