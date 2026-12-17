#include "system.h"
#include "q9scfdrv.h"
#include "q9rbfdrv.h"
static __attribute__((unused)) uint32_t ok(void *data,Q9_DevList *d)
{ (void)data;(void)d;return 0; }
#ifdef Q9_PKDVR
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
    return arm_services()->call(pb) || q9_getle32(pb,Q9X_SLEEP_SIGNAL);
}
#elif defined(Q9_TERM)
#include "q9io_abi.h"
#include "q9k_svcnum.h"
#include "../../../driver/video/winman/defaults.h"
static unsigned window_kcall(void *pb) { return arm_services()->call(pb); }
static int wm(unsigned op,uintptr_t a,unsigned unit) { return arm_services()->wm(op,a,unit); }
static void poll_console(void) { arm_services()->poll(); }
#include "../../../driver/scf/window_status.h"
static uint32_t attach(void *data,Q9_DevList *d)
{
    (void)data;
    if (d->unit >= WM_COUNT) return 221;
    return wm(Q9D_WINDOW_DEFAULTS,0,d->unit) ? 225 : 0;
}
static uint32_t detach(void *data,Q9_DevList *d)
{
    (void)data;
    if (d->unit) wm(Q9D_WINDOW_END,0,d->unit);
    return 0;
}
static int32_t ready(void *data,Q9_DevList *d)
{
    (void)data;
    if (d->unit && close_requested(d->unit)) return Q9_SCFDRV_EOF;
    poll_console();
    return wm(Q9D_RX_COUNT,0,d->unit);
}
static int32_t read_key(void *data,Q9_DevList *d)
{
    int n=ready(data,d);
    return n>0 ? wm(Q9D_READ,0,d->unit) : n<0 ? n : Q9_SCFDRV_AGAIN;
}
static uint32_t write_byte(void *data,Q9_DevList *d,uint8_t c)
{ (void)data;return wm(Q9D_WRITE_RECORD,c,d->unit) ? 225 : 0; }
static uint32_t status(void *data,Q9_DevList *d,uint16_t code,void *param)
{ (void)data;return window_status(d->unit,code,param); }
uint32_t start_binding(Q9_ScfDrvStatus *ops)
{
    ops->base=(Q9_ScfDrvDispatch){Q9_SCFDRV_STATUS_MAGIC,attach,detach,read_key,write_byte,ready};
    ops->getstat=status;
    return 0;
}
#else
static uint32_t volume(void *data,struct q9a_driver_instance *driver,struct q9_volume_id *id)
{
    (void)data;
    *driver=arm_services()->disk;
    *id=(struct q9_volume_id){0};
    return driver->entry?0:246;
}
uint32_t start_binding(Q9_RawDispatch *ops)
{
    ops->base.magic=Q9_RAWDRV_MAGIC;
    ops->base.init=ops->base.term=ok;
    ops->volume=volume;
    return 0;
}
#endif
