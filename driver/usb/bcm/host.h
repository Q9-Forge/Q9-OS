#pragma once
#include <stdint.h>
int q9_pi_usb_host(void);
int q9_pi_host_start(void);
void q9_pi_host_poll(void);
int q9_pi_host_key(void);
int64_t q9_pi_host_mouse(void);
unsigned q9_pi_host_devices(void);
struct q9_pi_host_status { unsigned hubs, devices, keyboards, mice; };
struct q9_pi_host_status q9_pi_host_status(void);
