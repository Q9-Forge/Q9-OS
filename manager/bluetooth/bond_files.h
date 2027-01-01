#ifndef Q9_BT_BOND_FILES_H
#define Q9_BT_BOND_FILES_H
#include "bonds.h"

/* Supply two distinct paths on persistent media. These paths contain only
 * sealed bytes because Q9 FAT volumes do not enforce private file ownership. */
struct q9_bt_bond_files {
    const char *slot[2];
};

void q9_bt_bond_files_io(struct q9_bt_bond_io *, struct q9_bt_bond_files *);
#endif
