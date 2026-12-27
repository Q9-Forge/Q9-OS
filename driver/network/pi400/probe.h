#pragma once
#include "../brcm/station.h"
#include "../brcm/scan.h"
struct pi400_station {
    struct q9_sd host;
    struct brcm_boot boot;
    struct brcm_scan scan;
    int ready, uploading, scanning;
};
int q9_pi400_wifi_probe(const struct q9a_driver_services *,struct pi400_station *,const struct q9_firmware_source *,int cooperative);
int q9_pi400_radio_off(const struct q9a_driver_services *);
