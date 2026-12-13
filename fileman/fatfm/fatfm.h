/* File manager instance configuration. */
#ifndef Q9A_FATFM_H
#define Q9A_FATFM_H
#include "../../include/q9driver.h"
#include "../../include/q9filejob.h"
/* Block driver already supplies an isolated, partition-relative device. */
#define Q9A_FATFM_VOLUME UINT32_MAX
#define Q9A_FATFM_ABI 1U
struct q9a_fatfm_config {
    uint32_t abi,partition,mode;
    char device[33];
    struct q9a_driver_instance block;
};
#endif
