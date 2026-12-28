#include "station.h"

/* Netip owns the caller side. Q9D_STATUS begins a new DHCP generation. */
int64_t q9_esp_station(void *state,uint64_t op,uintptr_t a,uintptr_t n)
{
    struct esp_sta *s=state;
    if(!s) return -1;
    uint32_t g=sta_load(&s->generation);
    switch(op) {
    case Q9D_NET_MTU: return 1500;
    case Q9D_NET_RX_BURST: return ESP_STA_DEPTH;
    case Q9D_CONNECTED: return (g&1) && s->active==g;
    case Q9D_RECONNECT:
        if(g&1) return 0;
        sta_store(&s->reconnect,1);
        return -1;
    case Q9D_STATUS:
        if(!(g&1) || !a || n!=sizeof s->mac) return -1;
        memcpy((void *)a,s->mac,sizeof s->mac);
        s->active=g;
        return 0;
    case Q9D_WRITE:
        if(g!=s->active) return -1;
        return sta_push(&s->tx,g,(const void *)a,n);
    case Q9D_READ: {
        if(!a || !(g&1) || s->active!=g) return -1;
        struct esp_sta_frame *f=sta_peek(&s->rx,g);
        if(!f) return 0;
        int length=(int)f->length;
        if(n>=f->length) memcpy((void *)a,f->bytes,f->length);
        else length=-1;
        sta_consume(&s->rx);
        return length;
    }
    default: return -1;
    }
}
