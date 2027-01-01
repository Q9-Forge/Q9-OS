#ifndef Q9_BT_BOND_WOLF_H
#define Q9_BT_BOND_WOLF_H
#ifndef WOLFSSL_USER_SETTINGS
#include <wolfssl/options.h>
#endif
#include <wolfssl/wolfcrypt/random.h>
#include "bonds.h"

/* The platform must supply a protected machine key and an initialized CSPRNG.
 * Keep both alive until the store is closed. Never store the key on /dd. */
struct q9_bt_bond_wolf {
    const uint8_t *key; /* 32 bytes */
    WC_RNG *rng;
};

int q9_bt_bond_wolf_crypto(struct q9_bt_bond_crypto *, struct q9_bt_bond_wolf *);
typedef int (*q9_bt_bond_key_load)(void *, uint8_t key[32]);

/* Fixed-address key session. A platform binds its protected key loader and
 * initialized CSPRNG; callers keep the session alive until the journal closes. */
struct q9_bt_wolf_key_session {
    q9_bt_bond_key_load load;
    void *context;
    struct q9_bt_bond_wolf provider;
    uint8_t key[32];
    int active;
};

/* Can be used directly as the device's open_key and close_key callbacks when
 * its platform context is this key session. No fallback key applies. */
int q9_bt_wolf_key_open(void *, struct q9_bt_bond_crypto *);
void q9_bt_wolf_key_close(void *);

struct q9_bt_bond_vault {
    struct q9_bt_bonds store;
    struct q9_bt_wolf_key_session session;
};

int q9_bt_bond_vault_open(struct q9_bt_bond_vault *, const struct q9_bt_bond_io *,
                         WC_RNG *, q9_bt_bond_key_load, void *);
void q9_bt_bond_vault_close(struct q9_bt_bond_vault *);

#endif
