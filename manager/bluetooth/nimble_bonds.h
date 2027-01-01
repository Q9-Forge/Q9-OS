#ifndef Q9_BT_NIMBLE_BONDS_H
#define Q9_BT_NIMBLE_BONDS_H

#include "bonds.h"

/* Call on the host worker after NimBLE's volatile store is initialized and
 * before enabling reconnects. The sealed journal is the persistent store. */
int q9_bt_nimble_load_bonds(const struct q9_bt_bonds *);
int q9_bt_nimble_save_bond(struct q9_bt_bonds *, const struct q9_bt_identity *, int authenticated);
int q9_bt_nimble_forget_bond(struct q9_bt_bonds *, const struct q9_bt_identity *);

#endif
