#pragma once
#include "q9driver.h"
/* Only the explicit maintenance operation supplies this borrowed transport. */
struct radio_trial {
    struct q9a_driver_instance transport;
    uint8_t *scratch;
    unsigned capacity,join;
};
struct pi400_station;
struct q9_wifi_chunk;
int pi400_stage(struct pi400_station *,const struct q9a_driver_services *,const struct q9_wifi_chunk *);
void pi400_cancel_join(struct pi400_station *,const struct q9a_driver_services *);
int pi400_profile(struct pi400_station *,const struct q9a_driver_services *,uint8_t *,int);
/* Keep the station on the network it joined last. Call repeatedly: zero when
 * associated, -Q9_ERR_EAGAIN while scanning or joining, otherwise this attempt
 * failed or there is no network to return to. force drops a live link first. */
int pi400_reconnect(struct pi400_station *,const struct q9a_driver_services *,int force);
struct trial_read { const char *name;void *dst;unsigned capacity; };
