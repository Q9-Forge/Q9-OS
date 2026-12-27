#include "shared.h"
#include "q9errno.h"
#include "../../../manager/network/common/socket.h"

/* CPU1 retains the path lock while CPU0 performs a single nonblocking
 * operation. No pointers cross cores, even if the service stops responding. */
int sock_request(struct q9_net_job *job,void *param)
{
    struct q9_radio_shared *r=Q9_RADIO;
    if(!job || job->op==NET_CHECK_PACKET) {
        uintptr_t addr=(uintptr_t)param;
        unsigned size=job?sizeof(struct q9_datagram):sizeof(struct q9_socket_info);
        return addr>=0x3ffcd000U && addr<=0x40000000U-size ? 0:-Q9_ERR_PARAM;
    }
    if((job->op==NET_BIND || job->op==Q9_CONN_OPEN) && job->rtt) return -Q9_ERR_PARAM;
    if(sta_load(&r->ready)!=Q9_RADIO_MAGIC || !sta_load(&r->online)) return -Q9_ERR_NOTRDY;
    uint32_t expected=0;
    if(!__atomic_compare_exchange_n(&r->socket_lock,&expected,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))
        return -Q9_ERR_NOTRDY;
    int rc=-Q9_ERR_NOTRDY;
    if(!sta_load(&r->socket_pending)) {
        _Static_assert(sizeof *job<=sizeof r->socket_job,"socket mailbox");
        job->ticket=++r->socket_serial;
        memcpy(r->socket_job,job,sizeof *job);
        sta_store(&r->socket_pending,1);
        uint32_t start,now;
        __asm__ volatile("rsr %0, ccount":"=a"(start));
        do {
            if(!sta_load(&r->socket_pending)) {
                if(!r->socket_result) {
                    memcpy(job,r->socket_job,sizeof *job);
                    rc=(int32_t)job->address;
                }
                break;
            }
            __asm__ volatile("rsr %0, ccount":"=a"(now));
        } while(now-start<24000000U);
    }
    sta_store(&r->socket_lock,0);
    return rc;
}
