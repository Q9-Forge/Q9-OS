#pragma once
#include "q9wifi.h"
/* One WPA2-Personal/CCMP exchange per association, then group key updates
 * for its lifetime. A repeated M3 or group message is answered again, but
 * a key already in use is never handed to the driver twice (fresh stays 0).
 * The caller keeps this state while associated and wipes it afterwards. */
struct q9_wpa {
    uint8_t pmk[32],snonce[32],anonce[32],ptk[48],gtk[16],rsc[6];
    uint8_t sta[6],ap[6],replay[8],gtk_index,phase,fresh;
    uint8_t response[135],plain[512];
};
enum { WPA_WAIT_M1, WPA_WAIT_M3, WPA_COMPLETE };
extern const uint8_t q9_wpa_rsn[22] __attribute__((visibility("hidden")));
int q9_wpa_init(struct q9_wpa *,struct q9_wifi_join *,const uint8_t *,const uint8_t *);
/* Input is an Ethernet frame from the associated AP. Returns response
 * length, zero for ignored frames, negative on failure. Sets fresh when
 * gtk, gtk_index and rsc hold a group key the driver does not have yet. */
int q9_wpa_input(struct q9_wpa *,uint8_t *,unsigned);
