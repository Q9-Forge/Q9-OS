#include "q9rt.h"
#include "q9k_svcnum.h"
#include "q9net.h"

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    if(!fp || (fp->param_size && (!fp->params || (*fp->params && *fp->params!='\r')))) {
        q9_putln(2,"Usage: ping");
        return Q9_ERR_PARAM;
    }
    uint8_t b[Q9_NET_SIZE]={0};
    q9_putle16(b,Q9X_PB_CODE,Q9_SVC_Q9_PING);
    q9_putle16(b,Q9X_PB_EDITION,Q9X_SVC_EDITION);
    q9_putle32(b,Q9X_PB_PARAMSIZE,sizeof b);
    for(unsigned i=0;i<400;i++) {
        uint32_t err=q9rt_syscall(b);
        if(err==Q9_ERR_EAGAIN) { q9_putln(2,"Gateway ping busy");return Q9_ERR_NOTRDY; }
        uint32_t result=q9_getle32(b,Q9_NET_STATE);
        if(err || result==Q9_PING_OFFLINE) {
            q9_putln(2,"Network unavailable");
            return Q9_ERR_NOTRDY;
        }
        if(result==Q9_PING_DONE) {
            q9_puts(1,"Gateway reply #");
            q9_putu32(1,q9_getle32(b,Q9_NET_TICKET));
            q9_puts(1," in ");
            q9_putu32(1,q9_getle32(b,Q9_NET_RTT));
            q9_putln(1," ms");
            return 0;
        }
        if(result==Q9_PING_TIMEOUT || q9_sleep(2)<0) break;
    }
    q9_putln(2,"Gateway ping timed out");
    return Q9_ERR_NOTRDY;
}
