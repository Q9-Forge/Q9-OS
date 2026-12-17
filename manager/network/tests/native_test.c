#include <assert.h>
#include <stdio.h>
#include "q9filejob.h"
#include "q9errno.h"
#include "../common/socket.h"
#define PEER_CHECK(x) assert(x)
#include "peer.h"
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
static uint32_t tick;
static unsigned connected=1;
static int64_t radio(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_MILLIS) return ++tick;
    if(op==Q9D_CONNECTED) return connected;
    if(op==Q9D_NET_MTU) return 480;
    if(op==Q9D_NET_RX_BURST) return 1;
    if(op==Q9D_STATUS && n==6) { memcpy((void *)a,(uint8_t[]){2,0,0,0,0,1},6);return 0; }
    return simulated_peer(ctx,op,a,n);
}
static int io(unsigned path,unsigned op,struct q9_net_job *data)
{
    struct q9a_rfm_job j={.name="/net",.name_size=5,.mode=3,.path=path,.operation=op,
        .data=(void *)data,.data_size=sizeof *data};
    assert(!q9a_driver_dispatch(NULL,Q9D_FILE_JOB,(uintptr_t)&j,sizeof j) && j.done);
    return j.result;
}
int main(void)
{
    struct q9_local_manager_config config={Q9_LOCAL_MANAGER_ABI,{NULL,radio}};
    assert(!q9a_driver_dispatch(NULL,Q9D_START,(uintptr_t)&config,sizeof config));
    struct q9_net_job j={0};
    assert(!io(0,Q9R_OPEN,NULL));
    for(int i=0;i<3;i++) {
        j.op=i==2?NET_STATS:Q9_GATEWAY;
        assert(io(0,Q9R_WRITE,&j)==sizeof j);
        assert(io(1,Q9R_WRITE,&j)==-Q9_ERR_EVBUSY);
        assert(io(1,Q9R_READ,&j)<0);
        for(int k=0;k<10;k++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
        assert(io(0,Q9R_READ,&j)==sizeof j && j.owner==Q9_PING_DONE);
        if(i<2) assert(j.rtt);
        else assert(q9_be_get(((struct q9_socket_stats *)j.bytes)->tx,4)==6);
    }
    j.op=Q9_GATEWAY;
    assert(io(0,Q9R_WRITE,&j)==sizeof j);
    assert(!io(0,Q9R_CLOSE,NULL));
    for(int k=0;k<10;k++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
    connected=0;
    assert(io(1,Q9R_WRITE,&j)==-Q9_ERR_NOTRDY);
    puts("PASS native netip DHCP, repeated ping, stats, isolation, abandoned query and link down");
}
