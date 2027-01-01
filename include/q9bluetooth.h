/* Q9 Bluetooth IOMan worker protocol, shared by native runtimes. */
#ifndef Q9_BLUETOOTH_H
#define Q9_BLUETOOTH_H

#include <stdint.h>

#define Q9_BT_DEVICE "/bt0"
#define Q9_BT_WORKER_PROTOCOL 1U
#define Q9_BT_HCI_PROTOCOL 2U
#define Q9_BT_VAULT_KEY_SIZE 32U
#define Q9_BT_FRAME_SIZE 1029U

enum q9_bt_frame_type {
    Q9_BT_FRAME_READY = 1, Q9_BT_FRAME_EVENT, Q9_BT_FRAME_ACL,
    Q9_BT_FRAME_COMMAND, Q9_BT_FRAME_KEYBOARD, Q9_BT_FRAME_RELEASE_KEYS,
    Q9_BT_FRAME_MOUSE, Q9_BT_FRAME_RELEASE_MOUSE
};

/* A provisioner opens /bt0 for reading to inspect the mailbox and opens it
 * for writing to deliver one key. The exclusive update path consumes it.
 * The mailbox never writes the supplied key to the filesystem. */
enum q9_bt_vault_status {
    Q9_BT_VAULT_WAITING = 0,
    Q9_BT_VAULT_QUEUED = 1,
    Q9_BT_VAULT_LOADED = 2
};

/* Driver control private to the local Bluetooth file manager. Acquiring must
 * fail if protected bond storage cannot be opened. Release is idempotent.
 * Poll advances one bounded slice and must never wait inside IOMan. */
enum q9_bt_device_operation {
    Q9_BT_DEVICE_ACQUIRE = 1,
    Q9_BT_DEVICE_POLL,
    Q9_BT_DEVICE_RELEASE
};

/* btserve writes a protocol byte to begin, then reads one status byte per
 * poll. A negative read is a device error. */
enum q9_bt_device_status {
    Q9_BT_DEVICE_IDLE = 0,
    Q9_BT_DEVICE_READY = 1
};

#endif
