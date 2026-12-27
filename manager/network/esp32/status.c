#include "q9rt.h"
#include "q9help.h"
#include "control.h"

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    if(fp && q9_help_requested(fp->params,fp->param_size)) {
#ifdef Q9_PING
        q9_putln(1,"Usage: ping (default gateway)");
#else
        q9_putln(1,"Usage: netstat (interface status and packet counts)");
#endif
        return 0;
    }
    if(fp && fp->params && fp->param_size && fp->params[0] && fp->params[0]!='\r')
        return Q9_ERR_PARAM;
    struct q9a_driver_instance dev;
    if(q9_radio_acquire(&dev)) return Q9_ERR_NOTRDY;
    struct q9_radio_stats info;
    int rc=0;
#ifdef Q9_PING
    rc=q9_radio_ping();
#endif
    q9_radio_stats(&info);
    q9_radio_release(&dev);
#ifdef Q9_PING
    if(rc) {
        q9_putln(2,info.online?"Gateway ping timed out":"Network unavailable");
        return Q9_ERR_NOTRDY;
    }
    q9_puts(1,"Gateway reply #");q9_putu32(1,info.pings);
    q9_puts(1," in ");q9_putu32(1,info.rtt);q9_putln(1," ms");
#else
    q9_puts(1,info.online?"netip up":"netip down");
    q9_puts(1,"  RX ");q9_putu32(1,info.rx);
    q9_puts(1,"  TX ");q9_putu32(1,info.tx);q9_putln(1,"");
#endif
    return rc;
}
