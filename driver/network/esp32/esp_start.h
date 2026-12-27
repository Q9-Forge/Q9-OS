#pragma once
#include "esp_wifi.h"
struct esp_sta;
int q9_radio_start(struct esp_sta *,wifi_config_t *);
int q9_radio_poll(void);
int q9_radio_scan(uint16_t *);
