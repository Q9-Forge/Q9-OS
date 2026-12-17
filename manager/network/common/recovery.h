#pragma once
#include "module.h"

/* netd is the sole caller. Retry DHCP on a live link and leave media
 * policy (including whether credentials can be reused) to the driver. */
static inline int q9_net_recover(struct q9_net_link *link,q9_net_entry dispatch,
                                 void *instance)
{
    link->lease=link->address=link->prefix=0;
    if(q9a_driver_call(&link->dev,Q9D_CONNECTED,0,0)!=1 &&
       q9a_driver_call(&link->dev,Q9D_RECONNECT,0,0)) return -1;
    return dispatch(instance,Q9_NET_ABI,link,NULL);
}
static inline unsigned q9_net_backoff(unsigned seconds)
{
    return seconds>=15?30:seconds*2;
}
