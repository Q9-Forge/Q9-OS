#include "control.h"
#include "shared.h"
#include "q9wifi.h"
#include "q9rt.h"

static int request(struct q9_radio_shared *r,unsigned op)
{
    if(sta_load(&r->request)) return -1;
    sta_store(&r->request,op);
    for(unsigned t=0;t<(op==RADIO_RESOLVE?3500U:1500U);t++) {
        if(!sta_load(&r->request)) return r->result ? -1 : 0;
        q9_sleep(2);
    }
    return -1;
}

int64_t q9_esp_radio(void *state,uint64_t op,uintptr_t a,uintptr_t n)
{
    struct q9_radio_shared *r=state;
    if(sta_load(&r->ready)!=Q9_RADIO_MAGIC) return -1;
    if(op==Q9D_MILLIS) return sta_load(&r->ms);
    if(op==Q9D_PROBE) return request(r,RADIO_SCAN)?-1:(int)r->count;
    if(op==Q9D_CONTROL) {
        const struct q9_wifi_join *j=(void *)a;
        if(!j || n!=sizeof *j || !j->ssid_len || j->ssid_len>32 ||
           !j->binary_pmk || j->key_len!=32 || sta_load(&r->request)) return -1;
        memcpy(r->ssid,j->ssid,j->ssid_len);
        const char hex[]="0123456789abcdef";
        for(unsigned i=0;i<32;i++) {
            r->key[2*i]=hex[j->key[i]>>4];
            r->key[2*i+1]=hex[j->key[i]&15];
        }
        return request(r,RADIO_JOIN);
    }
    if(op==Q9D_STOP) return request(r,RADIO_LEAVE);
    if(op==Q9D_CONNECTED) return sta_load(&r->sta.generation)&1;
    return -1;
}

uint32_t q9_radio_millis(void) { return sta_load(&Q9_RADIO->ms); }

int q9_radio_acquire(struct q9a_driver_instance *dev)
{
    struct q9_radio_shared *r=Q9_RADIO;
    uint32_t expected=0;
    if(sta_load(&r->ready)!=Q9_RADIO_MAGIC ||
       !__atomic_compare_exchange_n(&r->owner,&expected,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))
        return -1;
    *dev=(struct q9a_driver_instance){r,q9_esp_radio};
    return 0;
}

void q9_radio_release(struct q9a_driver_instance *dev)
{
    struct q9_radio_shared *r=dev->data;
    *dev=(struct q9a_driver_instance){0};
    sta_store(&r->owner,0);
}

int q9_radio_derive(struct q9_wifi_join *j)
{
    struct q9_radio_shared *r=Q9_RADIO;
    if(!j->ssid_len || j->ssid_len>32 || j->key_len<8 || j->key_len>63 ||
       sta_load(&r->request)) return -1;
    r->ssid_len=j->ssid_len;
    memcpy(r->ssid,j->ssid,j->ssid_len);
    memcpy(r->key,j->key,j->key_len);
    q9_clear_private(j->key,sizeof j->key);
    if(request(r,RADIO_DERIVE)) return -1;
    memcpy(j->key,r->pmk,32);
    q9_clear_private(r->pmk,32);
    j->key_len=32;
    j->binary_pmk=1;
    return 0;
}
int q9_radio_resolve(const char *name,unsigned n,uint32_t *address)
{
    struct q9a_driver_instance dev;
    struct q9_radio_shared *r=Q9_RADIO;
    if(!name || !address || !n || n>=sizeof r->hostname || q9_radio_acquire(&dev)) return -1;
    int rc=-1;
    if(sta_load(&r->online) && !sta_load(&r->request)) {
        memcpy(r->hostname,name,n);
        r->hostname[n]=0;
        rc=request(r,RADIO_RESOLVE);
        if(!rc) *address=r->resolved;
    }
    q9_radio_release(&dev);
    return rc;
}
int q9_radio_ping(void)
{
    return request(Q9_RADIO,RADIO_PING);
}
void q9_radio_stats(struct q9_radio_stats *s)
{
    struct q9_radio_shared *r=Q9_RADIO;
    s->online=sta_load(&r->online);
    s->rx=sta_load(&r->rx);
    s->tx=sta_load(&r->tx);
    s->pings=sta_load(&r->pings);
    s->rtt=sta_load(&r->rtt);
}
