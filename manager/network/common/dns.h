#pragma once
#include "service.h"

/* One absolute A query using the DHCP resolver. Call finish once the
 * service returns to IDLE, before submitting another exchange. */
struct q9_dns_query {
    uint16_t id,size,port;
    uint8_t name[255];
};
int q9_dns_start(struct q9_net_service *,struct q9_dns_query *,const char *,uint16_t);
int q9_dns_finish(const struct q9_net_service *,const struct q9_dns_query *,uint32_t *);
