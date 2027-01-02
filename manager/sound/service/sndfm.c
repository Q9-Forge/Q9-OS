/* Parameter-block binding. Only the service gate and tick stub are assembly. */
#include "../../../include/q9errno.h"
#include "q9io_32.h"
#include "q9fman_32.h"
#include "q9iosvc_32.h"
#include "q9endian.h"
#include "q9errno.h"
#include "q9k_port_api.h"
#include "pic_driver.h"
#include "../sndfm.c"

struct sound_path {
    Q9_PathCom com;
    unsigned stream;
};
static Q9_ModuleHeader *mixer;
static volatile unsigned busy;
extern void sound_tick(void) __attribute__((visibility("hidden")));

void sound_poll(void)
{
    if (!busy)
        q9a_driver_dispatch(0, Q9D_POLL, 0, 0);
}

static unsigned timer(int enable)
{
    uint32_t pb[Q9X_PB_MAXSIZE/4] = {0};
    pb[0] = Q9_SVC_IRQ | (Q9X_SVC_EDITION << 16);
    pb[Q9X_PB_PARAMSIZE/4] = sizeof pb;
    pb[Q9X_IRQ_VECTOR/4] = Q9X_VEC_IRQ_BASE | (2u << 16);
    pb[Q9X_IRQ_ENTRY/4] = enable ? (uintptr_t)sound_tick : 0;
    pb[Q9X_IRQ_STATICS/4] = (uintptr_t)&devices;
    return pc_kcall(pb);
}

static unsigned attach(Q9_DevList *dev)
{
    if (dev->intended_users > 1) return 0;
    Q9_ModuleHeader *m = dev->drv_module;
    if (!m || !dev->drv_static || dev->pd_size < sizeof(struct sound_path) ||
        m->size < sizeof(*m)+4 || m->data < m->size-4 ||
        m->exec < sizeof(*m) || m->exec >= m->size-4) return 225;
    if (load_driver("sndmix", &mixer, &devices.mixer)) return 221;
    uint8_t *image = dev->drv_static;
    for (unsigned i=0; i<m->size-4; ++i) image[i] = ((const uint8_t *)m)[i];
    devices.sink.data = image;
    devices.sink.entry = (q9a_driver_entry)(image+m->exec);
    fault = 0;
    saved_output = 0;
    named_paths = 0;
    int error = -q9a_driver_call(&devices.sink, Q9D_START, dev->unit, 0);
    if (!error) error = timer(1);
    if (error) {
        q9a_driver_call(&devices.sink, Q9D_STOP, 0, 0);
        unload_driver(&mixer, &devices.mixer);
    }
    return error;
}

static unsigned detach(Q9_DevList *dev)
{
    if (dev->intended_users > 1) return 0;
    /* With no other streams, drain the final partial queue before IOMan
       releases the driver. A disconnected controller must not block close. */
    for (unsigned i=0; i<32 && !fault; i++) {
        if (!q9a_driver_call(&devices.mixer,Q9D_STATUS,0,0) &&
            !q9a_driver_call(&devices.sink,Q9D_TX_FLUSH,0,0)) break;
        uint32_t pb[Q9X_PB_MAXSIZE/4] = {0};
        pb[0] = Q9_SVC_SLEEP | (Q9X_SVC_EDITION << 16);
        pb[Q9X_PB_PARAMSIZE/4] = sizeof pb;
        pb[Q9X_SLEEP_TICKS/4] = 2;
        pc_kcall(pb);
        /* Another open during Q$Sleep keeps the device and timer alive. */
        if (dev->intended_users > 1) return 0;
    }
    timer(0);
    int err = -q9a_driver_call(&devices.sink,Q9D_STOP,0,0);
    unload_driver(&mixer, &devices.mixer);
    return err;
}

/* The service ABI releases the mixer on last detach. A named Q9 event
 * preserves only the master percentage across opens, without pinning DMA. */
static int master_setting(int save, unsigned *value)
{
    const char *name = "sndmaster";
    uint32_t words[Q9X_PB_MAXSIZE/4] = {0};
    uint8_t *pb = (uint8_t *)words;
    q9_putle16(pb,Q9_PB_CODE,Q9_SVC_EVENT);
    q9_putle16(pb,Q9_PB_EDITION,Q9X_SVC_EDITION);
    q9_putle32(pb,Q9_PB_PARAM_SIZE,sizeof words);
    q9_putle16(pb,Q9X_EV_OP,Q9X_EVOP_LINK);
    q9_putle32(pb,Q9X_EV_LINK_NAME,(uintptr_t)name);
    int rc = pc_kcall(pb);
    unsigned id;
    if (rc == Q9_ERR_EVNF && save) {
        q9_putle16(pb,Q9X_EV_OP,Q9X_EVOP_CREAT);
        q9_putle16(pb,Q9X_EV_CR_PERM,0x300);
        q9_putle16(pb,Q9X_EV_CR_COLOR,0);
        q9_putle32(pb,Q9X_EV_CR_NAME,(uintptr_t)name);
        q9_putle32(pb,Q9X_EV_CR_VALUE,*value);
        rc = pc_kcall(pb);
        if (rc) return -rc;
        id = q9_getle32(pb,Q9X_EV_CR_ID);
    } else {
        if (rc) return -rc;
        id = q9_getle32(pb,Q9X_EV_ID);
        q9_putle16(pb,Q9X_EV_OP,save ? Q9X_EVOP_SET : Q9X_EVOP_READ);
        q9_putle32(pb,Q9X_EV_VALUE,*value);
        rc = pc_kcall(pb);
        if (!save && !rc) *value = q9_getle32(pb,Q9X_EV_VALUE);
    }
    q9_putle16(pb,Q9X_EV_OP,Q9X_EVOP_UNLNK);
    q9_putle32(pb,Q9X_EV_ID,id);
    pc_kcall(pb);
    return -rc;
}

static int request(unsigned op, uint8_t *pb, struct sound_path *path)
{
    unsigned id = path->stream;
    switch (op) {
    case Q9_FM_OPEN:
    case Q9_FM_CREATE: {
        if (!(path->com.mode & 2)) return -Q9_ERR_BMODE;
        const struct audio_open open = {(const char *)path->com.name, 0, 100};
        int rc = q9a_driver_dispatch(0,AUDIO_OPEN,(uintptr_t)&open,sizeof open);
        if (rc < 0) return rc;
        path->stream = rc;
        if (q9a_driver_call(&devices.mixer,AUDIO_USERS,0,0)==1) {
            struct audio_param p = {Q9A_SS_SND_MASTER,0};
            if (!master_setting(0,&p.value))
                q9a_driver_dispatch(0,AUDIO_SET,path->stream,(uintptr_t)&p);
        }
        return 0;
    }
    case Q9_FM_DUP: return 0;
    case Q9_FM_CLOSE:
        return path->com.open_count ? 0 : q9a_driver_dispatch(0,AUDIO_CLOSE,id,0);
    case Q9_FM_WRITE: {
        struct q9a_output_span span = {
            (void *)q9_getle32(pb,Q9_IO_WRITE_BUFFER), q9_getle32(pb,Q9_IO_WRITE_COUNT)
        };
        int rc = q9a_driver_dispatch(0,Q9D_WRITE,id,(uintptr_t)&span);
        q9_putle32(pb,Q9_IO_WRITE_COUNT,rc < 0 ? 0 : rc);
        return rc;
    }
    case Q9_FM_SETSTAT:
    case Q9_FM_GETSTAT: {
        int get = op == Q9_FM_GETSTAT;
        struct audio_param p = {
            q9_getle16(pb,Q9_IO_GETSTAT_CODE), q9_getle32(pb,Q9_IO_GETSTAT_PARAM)
        };
        if (get && !p.value) return -225;
        if (!get && p.code == Q9A_SS_SND_MASTER) {
            if (p.value > 100) return -225;
            if (fault) return fault;
            int error = master_setting(1,&p.value);
            if (error) return error;
        }
        int rc = q9a_driver_dispatch(0,get ? AUDIO_GET : AUDIO_SET,id,(uintptr_t)&p);
        if (get && rc >= 0) q9_putle32((void *)p.value,0,rc);
        return rc;
    }
    default: return -208;
    }
}

unsigned sound_dispatch(void *state, unsigned op, uint8_t *pb, void *arg)
{
    (void)state;
    if (op == Q9_FM_ATTACH) return attach(arg);
    if (op == Q9_FM_DETACH) return detach(arg);
    busy = 1;
    int result = request(op,pb,arg);
    busy = 0;
    return result < 0 ? -result : 0;
}
