/* Bounded startup client using the shared SNTP packet checks and native UDP. */
#include "abi.h"
#include <programs/user.h>
#include "q9help.h"
#include "q9socket.h"
#include "query.h"
#include "../common/sntp.h"

extern int q9_is_system_user(void);

static int resolve_server(const char *name,unsigned length,uint32_t *address)
{
    int fd=q9_open("/net",Q9_UPDATE);
    if(fd<0) return fd;
    struct q9_net_job query={.op=Q9_RESOLVE,.length=length};
    for(unsigned i=0;i<length;i++) query.bytes[i]=name[i];
    int rc=native_net_query(fd,&query);
    q9_close(fd);
    if(rc) return -rc;
    if(!query.address) return -Q9_ERR_NOTRDY;
    *address=query.address;
    return 0;
}

static int exchange(int fd,uint32_t address,uint32_t *utc)
{
    struct q9_datagram packet={0};
    struct q9a_time start,end;
    uint8_t sent[8];
    q9_be_put(packet.address,4,address);
    q9_be_put(packet.port,2,123);
    q9_be_put(packet.length,2,SNTP_PACKET_SIZE);
    for(unsigned tick=0;;tick++) {
        if(call(Q9A_TIME,(uintptr_t)&start,0).value<0) return -Q9_ERR_NOTRDY;
        sntp_request(packet.data,start.seconds,start.usecs,1000000);
        int rc=q9_setstat(fd,Q9_SS_SENDTO,&packet);
        if(!rc) break;
        if(rc!=-Q9_ERR_EAGAIN) return rc;
        if(tick==99 || q9_sleep(2)<0) return -Q9_ERR_NOTRDY;
    }
    for(unsigned i=0;i<sizeof sent;i++) sent[i]=packet.data[40+i];
    for(unsigned tick=0;tick<300;tick++) {
        int rc=q9_getstat(fd,Q9_SS_RECVFROM,&packet);
        if(rc<0 && rc!=-Q9_ERR_EAGAIN) return rc;
        if(!rc && q9_be_get(packet.address,4)==address && q9_be_get(packet.port,2)==123) {
            if(call(Q9A_TIME,(uintptr_t)&end,0).value<0) return -Q9_ERR_NOTRDY;
            uint64_t sent_ms=(uint64_t)start.seconds*1000+start.usecs/1000;
            uint64_t received_ms=(uint64_t)end.seconds*1000+end.usecs/1000;
            if(received_ms<sent_ms || received_ms-sent_ms>3000 ||
               sntp_decode(packet.data,q9_be_get(packet.length,2),sent,
                           end.seconds,(unsigned)(received_ms-sent_ms),utc)) return -Q9_ERR_PARAM;
            return 0;
        }
        if(q9_sleep(2)<0) break;
    }
    return -Q9_ERR_NOTRDY;
}

int32_t q9_main_native(const char *args,uint32_t length)
{
    if(q9_help_requested(args,length)) {
        q9_putln(1,"Usage: sntp [hostname]\rPurpose: synchronize the system clock to UTC.");
        return 0;
    }
    if(!q9_is_system_user()) return Q9_ERR_PERMIT;
    if(length>253) return Q9_ERR_PARAM;
    for(unsigned i=0;i<length;i++)
        if((unsigned char)args[i]<=32 || (unsigned char)args[i]>=127) return Q9_ERR_PARAM;
    if(!length) { args=SNTP_HOST;length=sizeof(SNTP_HOST)-1; }

    int rc=-Q9_ERR_NOTRDY;
    for(unsigned attempt=0;attempt<4;attempt++) {
        if(attempt && q9_sleep(101)<0) break;
        uint32_t address,utc;
        rc=resolve_server(args,length,&address);
        if(rc<0) continue;
        int fd=q9_socket(Q9_SOCK_DGRAM);
        if(fd<0) { rc=fd;continue; }
        rc=exchange(fd,address,&utc);
        q9_close(fd);
        if(rc==-Q9_ERR_PARAM) {
            q9_putln(2,"SNTP reply rejected");
            return Q9_ERR_PARAM;
        }
        if(rc<0) continue;
        /* Leave the hardware RTC alone. Each boot can synchronize independently. */
        rc=(int)call4(Q9A_STIME,utc,2,0,0).value;
        if(!rc) q9_putln(1,"UTC synchronized");
        return -rc;
    }
    q9_putln(2,"SNTP unavailable");
    return -rc;
}
