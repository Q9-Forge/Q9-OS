#pragma once
#include <stdint.h>

/* Synchronous Q9D_CONTROL input for personal WPA2 (CCMP). Never persist. */
struct q9_wifi_join {
    uint8_t ssid[32],key[63],ssid_len,key_len,binary_pmk;
};
static inline void q9_clear_private(void *ptr,unsigned n)
{
    volatile uint8_t *p=ptr;
    while(n--) *p++=0;
}
