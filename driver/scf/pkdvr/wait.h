#include "q9k_svcnum.h"
#include "q9iosvc_32.h"
#include "q9endian.h"
unsigned pk_wait(void)
{
    uint8_t pb[Q9X_PB_MAXSIZE]={0};
    q9_putle16(pb,Q9_PB_CODE,Q9_SVC_SLEEP);
    q9_putle16(pb,Q9_PB_EDITION,1);
    q9_putle32(pb,Q9_PB_PARAM_SIZE,sizeof pb);
    q9_putle32(pb,Q9X_SLEEP_TICKS,1);
    return pk_call(pb) || q9_getle32(pb,Q9X_SLEEP_SIGNAL);
}
