/* Native file-manager instance configuration, used only inside EL1. */
#ifndef Q9A_FATFM_H
#define Q9A_FATFM_H
#include "drivers/native.h"
#include "rfm.h"
#define Q9A_FATFM_ABI 1U
struct q9a_fatfm_config {
    uint32_t abi,partition,mode;
    char device[33];
    struct q9a_driver_instance block;
};
#endif
