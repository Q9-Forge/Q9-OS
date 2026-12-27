#pragma once
struct esp_sta;
int q9_radio_bind(struct esp_sta *);
void q9_radio_link(int);
int q9_radio_service(void);
