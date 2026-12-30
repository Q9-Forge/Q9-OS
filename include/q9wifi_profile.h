#pragma once
#include "q9wifi.h"
#include "q9crc32.h"

/* Local FAT profile, outside the distribution. CRC detects corruption
 * only. Anyone with read access to this file can use the network. */
#define Q9_WIFI_PROFILE_PATH "Q9LOCAL/ZERO.PMK"
enum { Q9_PROFILE_DATA=65, Q9_PROFILE_SIZE=8+Q9_PROFILE_DATA+4 };
#define Q9_NETWORK_DIR "/dd/ETC"                    /* network settings of this computer */
#define Q9_WIFI_NATIVE_PATH Q9_NETWORK_DIR "/wifi.pmk"
#define Q9_WIFI_FORMER_PATH "/dd/SYS/PI400.PMK"     /* read when the file above is missing */
enum { Q9_SS_WIFI_PROFILE=0x7310 };
static inline int q9_profile_pack(uint8_t *frame,const uint8_t *ssid,unsigned len,const uint8_t *pmk)
{
    const char magic[]="Q9PMK001";
    if(!len || len>32) return 0;
    for(unsigned i=0;i<8;i++) frame[i]=magic[i];
    frame[8]=len;
    for(unsigned i=0;i<32;i++) {
        frame[9+i]=i<len?ssid[i]:0;
        frame[41+i]=pmk[i];
    }
    uint32_t crc=q9_crc32(frame,Q9_PROFILE_SIZE-4);
    for(unsigned i=0;i<4;i++) frame[Q9_PROFILE_SIZE-4+i]=crc>>(8*i);
    return 1;
}
static inline int q9_profile_unpack(struct q9_wifi_join *join,uint8_t *frame,size_t n)
{
    const char magic[]="Q9PMK001";
    int ok=0;
    q9_clear_private(join,sizeof *join);
    if(n!=Q9_PROFILE_SIZE) goto done;
    for(unsigned i=0;i<8;i++) if(frame[i]!=magic[i]) goto done;
    uint32_t crc=q9_crc32(frame,n-4);
    for(unsigned i=0;i<4;i++) if(frame[n-4+i]!=(uint8_t)(crc>>(8*i))) goto done;
    if(!frame[8] || frame[8]>32) goto done;
    for(unsigned i=frame[8];i<32;i++) if(frame[9+i]) goto done;
    join->ssid_len=frame[8];
    for(unsigned i=0;i<join->ssid_len;i++) join->ssid[i]=frame[9+i];
    for(unsigned i=0;i<32;i++) join->key[i]=frame[41+i];
    join->key_len=32;
    join->binary_pmk=1;
    ok=1;
done:
    q9_clear_private(frame,n);
    return ok;
}
