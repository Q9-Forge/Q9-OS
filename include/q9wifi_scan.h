#pragma once
#include <stdint.h>
/* Wi-Fi survey on a /net path. SetStat starts it and returns EAGAIN until it
 * is complete. Each GetStat then returns the next entries, strongest first,
 * until count is zero. Names are raw bytes from the air: check before display. */
#define Q9_SS_WIFI_SCAN 0x7312U
#define Q9_WIFI_SCAN_FAILED 0xF4 /* the common number for a read error */
enum { Q9_WIFI_PRIVATE=1, Q9_WIFI_WPA=2, Q9_WIFI_WPA2=4, Q9_WIFI_WPA3=8, Q9_WIFI_LOGIN=16,
       Q9_WIFI_CURRENT=128 };
struct q9_wifi_network {
    uint8_t bssid[6],ssid[32],length,channel,flags;
    int8_t rssi; /* dBm */
};
#define Q9_WIFI_PAGE 11U
struct q9_wifi_scan {
    uint8_t count,total,overflow,reserved;
    struct q9_wifi_network network[Q9_WIFI_PAGE];
};
_Static_assert(sizeof(struct q9_wifi_network)==42 && sizeof(struct q9_wifi_scan)<=512,"scan page layout");
