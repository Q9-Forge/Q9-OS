/* Q9D_START payload for a block-backed file manager. One instance per
 * volume. A rejected START must not retain references or start asynchronous
 * work. The shared block driver owns hardware lifetime independently. */
#ifndef Q9_BLOCK_MANAGER_H
#define Q9_BLOCK_MANAGER_H
#include "q9driver.h"
#include "q9filejob.h"
/* Block driver already supplies an isolated, partition-relative device. */
#define Q9_BLOCK_MANAGER_VOLUME UINT32_MAX
#define Q9_BLOCK_MANAGER_ABI 2U
struct q9_block_manager_config {
    uint32_t abi,partition,mode;
    char device[33];
    struct q9a_driver_instance block;
    /* System time in seconds since 1970, 0 while the clock is not set. May be null. */
    uint32_t (*seconds)(void);
};
#endif
