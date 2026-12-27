#pragma once
#include "socket.h"
#include "recovery.h"

/* Single-owner, nonblocking binding for boards without a separate netd
 * process. Only netip touches DHCP, sockets, timers or packet buffers. */
int netip_entry(void *,unsigned,struct q9_net_link *,struct q9_net_job *);
struct q9_resident {
    struct q9_net_link link;
    struct q9_net_job job;
    unsigned active,leased,pending,serial,rx,tx;
    uint32_t next_sample;
};
static inline int q9_resident_begin(struct q9_resident *s)
{
    s->pending=s->leased=0;
    s->active=netip_begin(&s->link)==0;
    s->next_sample=s->link.millis();
    return s->active?0:-1;
}
static inline void q9_resident_sample(struct q9_resident *s)
{
    struct q9_net_job info={.op=NET_IFINFO};
    netip_entry(NULL,Q9_NET_PATH_ABI,NULL,&info);
    s->leased=info.address==0;
    info.op=NET_STATS;
    netip_entry(NULL,Q9_NET_PATH_ABI,NULL,&info);
    if(!info.address) {
        struct q9_socket_stats stats;
        __builtin_memcpy(&stats,info.bytes,sizeof stats);
        s->rx=q9_be_get(stats.rx,4);
        s->tx=q9_be_get(stats.tx,4);
    }
}
/* Submit to the same single-owner job slot as gateway requests.
 * The caller retains no buffer references while the resolver is active. */
static inline int q9_resident_resolve(struct q9_resident *s,const char *name)
{
    if(!s->active || !s->leased || s->pending || !name) return -1;
    unsigned n=0;
    while(n<254 && name[n]) n++;
    if(!n || n==254) return -1;
    if(!++s->serial) s->serial++;
    s->job=(struct q9_net_job){.op=Q9_RESOLVE,.ticket=s->serial,.length=n};
    __builtin_memcpy(s->job.bytes,name,n);
    s->pending=1;
    return 0;
}
static inline int q9_resident_poll(struct q9_resident *s,int ping)
{
    if(!s->active) return Q9_PING_OFFLINE;
    if(ping && !s->pending && s->leased) {
        if(!++s->serial) s->serial++;
        s->job=(struct q9_net_job){.op=Q9_GATEWAY,.ticket=s->serial};
        s->pending=1;
    }
    int rc=netip_entry(NULL,Q9_NET_ABI,NULL,s->pending?&s->job:NULL);
    if(rc==Q9_PING_OFFLINE) s->active=s->leased=0;
    if(rc!=Q9_PING_PENDING) s->pending=0;
    uint32_t now=s->link.millis();
    if(s->active && ((int32_t)(now-s->next_sample)>=0 || rc==Q9_PING_DONE)) {
        q9_resident_sample(s);
        s->next_sample=now+250;
    }
    return rc;
}
