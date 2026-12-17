#pragma once
#include "service.h"

#define Q9_DNS_ALIASES 8
struct q9_dns_query {
    uint16_t id,port;
    unsigned server,depth;
    uint32_t started,ttl,cached,generation;
    struct q9_dns_name chain[Q9_DNS_ALIASES+1];
};
/* Call finish at IDLE, including on transport timeouts. A positive return
 * means another exchange is pending, zero returns the address. */
int q9_dns_start(struct q9_net_service *,struct q9_dns_query *,const char *,uint16_t);
int q9_dns_finish(struct q9_net_service *,struct q9_dns_query *,uint32_t *);
