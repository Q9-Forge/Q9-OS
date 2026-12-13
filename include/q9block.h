/* Sector devices use the same Q9D_BLOCK_* requests as SD and AHCI.
 * The caller owns the state and supplies the descriptor at first attach. */
#ifndef Q9_BLOCK_H
#define Q9_BLOCK_H
#include "q9driver.h"
struct q9_block_config {
    uintptr_t port;
    uint32_t unit, mode;
};
typedef int (*q9_block_bind)(void *, size_t, const struct q9_block_config *,
                             struct q9a_driver_instance *);
#endif
