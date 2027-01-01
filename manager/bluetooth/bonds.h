/* Two-slot persistence for opaque BLE host-stack bond records. */
#ifndef Q9_BT_BONDS_H
#define Q9_BT_BONDS_H
#include "service.h"

enum { Q9_BT_BOND_DATA = 224, Q9_BT_BOND_IMAGE = 1024, Q9_BT_BOND_DAMAGED = -2 };

struct q9_bt_bond {
    struct q9_bt_identity identity;
    uint8_t authenticated, length;
    uint8_t data[Q9_BT_BOND_DATA];
};

struct q9_bt_bond_io {
    void *context;
    /* Return a byte count, zero for a missing slot, or a negative error. */
    int (*read)(void *, unsigned slot, uint8_t *, size_t);
    /* A successful write includes closing and syncing the file. */
    int (*write)(void *, unsigned slot, const uint8_t *, size_t);
    int (*remove)(void *, unsigned slot);
};

struct q9_bt_bond_crypto {
    void *context;
    /* An AEAD provider owns the key and nonce. Return a positive output
     * length on success or a negative error. The provider must authenticate
     * the entire record, including its generation, before releasing bytes. */
    int (*seal)(void *, const uint8_t *, size_t, uint8_t *, size_t);
    int (*unseal)(void *, const uint8_t *, size_t, uint8_t *, size_t);
};

struct q9_bt_bonds {
    struct q9_bt_bond_io io;
    struct q9_bt_bond_crypto crypto;
    struct q9_bt_bond entries[Q9_BT_PEERS];
    uint32_t generation;
    unsigned count, slot;
};

int q9_bt_bonds_open(struct q9_bt_bonds *, const struct q9_bt_bond_io *,
                     const struct q9_bt_bond_crypto *);
const struct q9_bt_bond *q9_bt_bonds_find(const struct q9_bt_bonds *,
                                           const struct q9_bt_identity *);
int q9_bt_bonds_put(struct q9_bt_bonds *, const struct q9_bt_bond *);
int q9_bt_bonds_forget(struct q9_bt_bonds *, const struct q9_bt_identity *);
void q9_bt_bonds_close(struct q9_bt_bonds *);
#endif
