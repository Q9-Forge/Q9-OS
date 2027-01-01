#ifndef Q9_BT_CLASSIC_VAULT_H
#define Q9_BT_CLASSIC_VAULT_H

#include "bond_wolf.h"
#include "classic_runtime.h"

/* Retain the platform key handle and initialized RNG until runtime shutdown.
 * A failed key load leaves the Classic radio worker inactive. */
int q9_bt_classic_vault_init(struct q9_bt_classic_runtime *, struct q9_bt_wolf_key_session *,
                             const struct q9_bt_classic_runtime_config *);

#endif
