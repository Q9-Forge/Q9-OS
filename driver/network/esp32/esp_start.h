#pragma once
#include "esp_wifi.h"
struct esp_sta;
int q9_radio_start(struct esp_sta *,wifi_config_t *);
int q9_radio_poll(void);
int q9_radio_scan(uint16_t *);

/* Called once per failed acquisition, never for a working lease.
 * Reassociate on a silent link, or after two failed DHCP rounds if
 * unrelated traffic still arrives. The worker owns the retry timer. */
static inline int q9_radio_rejoin(unsigned *failures,unsigned received)
{
    if(received && !*failures) { *failures=1;return 0; }
    *failures=0;
    return 1;
}
