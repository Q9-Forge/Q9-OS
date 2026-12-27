#include "q9help.h"
#include "q9rt.h"
#include "q9k_svcnum.h"
#include "q9query.h"
#include <netdb.h>
#include "q9sock.h"

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: ping [host]");
        return 0;
    }
    (void)state;
    if(!fp || (fp->param_size && !fp->params)) return Q9_ERR_PARAM;
    char name[254];
    unsigned n=0;
    while(n<fp->param_size && fp->params[n] && fp->params[n]!='\r') {
        if(n>=sizeof name-1 || fp->params[n]<=' ') {
            q9_putln(2,"Usage: ping [host]");
            return Q9_ERR_PARAM;
        }
        name[n]=fp->params[n];n++;
    }
    if(n) {
        name[n]=0;
        struct hostent *h=gethostbyname(name);
        if(!h) { q9_putln(2,"Host lookup failed");return Q9_ERR_NOTRDY; }
        uint32_t addr=q9_be_get((const uint8_t *)h->h_addr,4),ms=0;
        if(q9_query_ex(Q9_ECHO_HOST,&addr,0,NULL,0,0,&ms)<0) {
            q9_putln(2,"Host ping failed");return Q9_ERR_NOTRDY;
        }
        q9_puts(1,"Host reply in ");q9_putu32(1,ms);q9_putln(1," ms");
        return 0;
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
