#pragma once
#include "q9driver.h"
#include <string.h>

/* Single producer and consumer in each direction. Only owned Ethernet
 * frames cross the boundary between call0 Q9 and the windowed radio code. */
enum { ESP_STA_DEPTH=2, ESP_STA_FRAME=1514 };
struct esp_sta_frame {
    uint32_t generation, length;
    uint8_t bytes[ESP_STA_FRAME];
};
struct esp_sta_ring {
    uint32_t head,tail;
    struct esp_sta_frame frames[ESP_STA_DEPTH];
};
struct esp_sta {
    struct esp_sta_ring rx,tx;
    uint8_t mac[6];
    uint32_t generation; /* odd while associated */
    uint32_t reconnect;
    uint32_t active; /* last generation acknowledged by netip */
};
static inline uint32_t sta_load(const uint32_t *p)
{ return __atomic_load_n(p,__ATOMIC_ACQUIRE); }
static inline void sta_store(uint32_t *p,uint32_t v)
{ __atomic_store_n(p,v,__ATOMIC_RELEASE); }

/* One event dispatcher owns link transitions. Never reset a ring while
 * its other endpoint might still own a slot. */
static inline void sta_link(struct esp_sta *s,int up)
{
    uint32_t g=sta_load(&s->generation);
    if((g&1U)!=(unsigned)!!up) sta_store(&s->generation,g+1);
}
static inline int sta_push(struct esp_sta_ring *q,uint32_t g,const void *p,uintptr_t n)
{
    uint32_t h=sta_load(&q->head);
    if(!(g&1) || !p || n<14 || n>ESP_STA_FRAME ||
       h-sta_load(&q->tail)>=ESP_STA_DEPTH) return -1;
    struct esp_sta_frame *f=&q->frames[h%ESP_STA_DEPTH];
    f->generation=g;
    f->length=n;
    memcpy(f->bytes,p,n);
    sta_store(&q->head,h+1);
    return 0;
}
static inline void sta_consume(struct esp_sta_ring *q)
{ sta_store(&q->tail,sta_load(&q->tail)+1); }
static inline struct esp_sta_frame *sta_peek(struct esp_sta_ring *q,uint32_t g)
{
    uint32_t t=sta_load(&q->tail),end=sta_load(&q->head);
    while(t!=end) {
        struct esp_sta_frame *f=&q->frames[t%ESP_STA_DEPTH];
        if(f->generation==g) return f;
        if((int32_t)(f->generation-g)>0) return NULL; /* newer link */
        sta_store(&q->tail,++t);
    }
    return NULL;
}
int64_t q9_esp_station(void *,uint64_t,uintptr_t,uintptr_t);
