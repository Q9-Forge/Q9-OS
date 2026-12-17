#pragma once
#include "q9driver.h"
/* Only the explicit maintenance operation supplies this borrowed transport. */
struct radio_trial {
    struct q9a_driver_instance transport;
    uint8_t *scratch;
    unsigned capacity,join;
};
struct trial_read { const char *name;void *dst;unsigned capacity; };
