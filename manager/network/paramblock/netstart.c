/* Activate a previously loaded network stack from the startup procedure. */
#include "q9help.h"
#include "q9rt.h"
#include "q9k_svcnum.h"

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: netstart");
        return 0;
    }
    (void)state;
    if(!fp || fp->owner) return Q9_ERR_PERMIT;
    uint32_t pb[3]={Q9_SVC_Q9_NETSTART | (Q9X_SVC_EDITION<<16),0,sizeof pb};
    return q9rt_syscall((uint8_t *)pb);
}
