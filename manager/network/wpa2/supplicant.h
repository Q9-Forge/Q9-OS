#pragma once
#include "q9wifi.h"
/* One WPA2-Personal/CCMP exchange per association. No key retransmission
 * to the driver on a duplicate M3. The caller wipes this entire state. */
struct q9_wpa {
    uint8_t pmk[32],snonce[32],anonce[32],ptk[48],gtk[16],rsc[6];
    uint8_t sta[6],ap[6],replay[8],gtk_index,phase;
    uint8_t response[135],plain[512];
};
enum { WPA_WAIT_M1, WPA_WAIT_M3, WPA_COMPLETE };
extern const uint8_t q9_wpa_rsn[22] __attribute__((visibility("hidden")));
int q9_wpa_init(struct q9_wpa *,struct q9_wifi_join *,const uint8_t *,const uint8_t *);
/* Input is an Ethernet frame from the associated AP. Returns response
 * length, zero for ignored frames, negative on failure. */
int q9_wpa_input(struct q9_wpa *,uint8_t *,unsigned);
