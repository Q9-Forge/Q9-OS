#pragma once
#include "q9driver.h"
#include "q9net.h"

/* The worker owns the request until the module reports completion.
 * All protocol state stays private to the resident netip instance. */
#define Q9_NET_ABI 1U
#define Q9_NET_STREAM_ABI 2U /* one nonblocking stream operation, no polling */
struct q9_net_link {
    struct q9a_driver_instance dev;
    uint32_t (*millis)(void);
    uint32_t lease,address,prefix;
};
struct q9_net_job {
    uint32_t owner,op,address,port,length,rtt,ticket;
    uint8_t bytes[Q9_NET_CAP+1];
};
/* Start acquisition without waiting for the lease. Poll with Q9_NET_ABI. */
int netip_begin(struct q9_net_link *);
/* A link starts DHCP. Otherwise poll once, submitting a new request only
 * when ticket is nonzero. A null job means background maintenance. */
typedef int (*q9_net_entry)(void *,unsigned,struct q9_net_link *,struct q9_net_job *);
