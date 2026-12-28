#pragma once
#include "station.h"
/* Fixed shared DRAM excluded from both heaps. Single command producer. */
struct q9_radio_shared {
    struct esp_sta sta;
    uint32_t ready,ms,request,result,count,owner,booted;
    uint8_t ssid[32],key[64];
    uint32_t flash_ready,write_pending,address,buffer,write_error,active_bank;
    uint32_t online,rx,tx,pings,rtt,ssid_len;
    uint8_t pmk[32];
    /* Dedicated slot, so a delayed reply cannot touch a caller's stack. */
    uint32_t socket_lock,socket_pending,socket_serial,socket_result;
    uint32_t socket_job[128];
    char hostname[254];
    uint32_t resolved;
};
#define Q9_RADIO ((struct q9_radio_shared *)0x3ffcb000U)
#define Q9_RADIO_MAGIC 0x51395232U
enum { RADIO_IDLE, RADIO_SCAN, RADIO_JOIN, RADIO_LEAVE, RADIO_DERIVE, RADIO_PING, RADIO_RESOLVE };
_Static_assert(sizeof(struct q9_radio_shared)<=8192,"radio mailbox overflow");
int64_t q9_esp_radio(void *,uint64_t,uintptr_t,uintptr_t);
