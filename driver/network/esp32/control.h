#pragma once
#include "q9driver.h"
int q9_radio_acquire(struct q9a_driver_instance *dev);
void q9_radio_release(struct q9a_driver_instance *dev);
uint32_t q9_radio_millis(void);
#include "q9wifi.h"
struct q9_radio_stats { uint32_t online,rx,tx,pings,rtt; };
int q9_radio_derive(struct q9_wifi_join *);
int q9_radio_resolve(const char *,unsigned,uint32_t *);
int q9_radio_ping(void);
void q9_radio_stats(struct q9_radio_stats *);
