//-------------------------------------------------------------------------------------------------
// File:         q9scf.c
//
// Description:  shared Sequential Character File Manager (module "scf"): handles Attach, Detach,
//               Open, Create, Close, Dup, Read, ReadLn (with echo, backspace editing and CR/LF
//               normalization), Write, WritLn (with auto-LF), GetStat and SetStat. Built as
//               position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "../../../include/q9errno.h"
#include "q9scf.h"
#include "q9io_abi.h"
#include "terminal.h"
#include "line.h"
#include "q9endian.h"
#include "q9iosvc_32.h"
#include "q9path_info.h"
#include "q9k_svcnum.h"


#define MODE_READ       0x01U
#define MODE_WRITE      0x02U

#define SS_OPT          0x00U       // GetStat/SetStat: path options (32-byte option block)
#define SS_READY        0x01U       // GetStat: number of input bytes ready
#define SS_EOF          0x06U       // GetStat: end of file status
#define SS_DEVNM        0x0EU       // GetStat: device descriptor name

#define OPT_BLOCK_LEN   32U         // classic SCF option block size
//-------------------------------------------------------------------------------------------------
// Function:     sleep_tick
// Description:  Yield the CPU for one clock tick via Q$Sleep while waiting for serial input.
// Parameter:    void                             no parameter
// Return:       uint32_t                         signal number if interrupted, 0 otherwise
//-------------------------------------------------------------------------------------------------
static uint32_t sleep_tick(void)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t i;

    for (i = 0U; i < Q9X_PB_MAXSIZE; ++i)
        b[i] = 0U;
    b[Q9_PB_CODE] = (uint8_t)(Q9_SVC_SLEEP & 0xFFU);
    b[Q9_PB_CODE + 1U] = (uint8_t)((Q9_SVC_SLEEP >> 8) & 0xFFU);
    b[Q9_PB_EDITION] = 1U;
    q9_putle32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_SLEEP_TICKS, 1U);
    (void)q9scfx_kcall(b);
    return q9_getle32(b, Q9X_SLEEP_SIGNAL);
}

//-------------------------------------------------------------------------------------------------
// Function:     drv_dispatch
// Description:  Return the validated driver dispatch table for a device, or 0 if unavailable.
// Parameter:    Q9_DevList *dev                  device table entry
// Return:       Q9_ScfDrvDispatch *              dispatch table or 0
//-------------------------------------------------------------------------------------------------
static Q9_ScfDrvDispatch *drv_dispatch(Q9_DevList *dev)
{
    Q9_ScfDrvDispatch *d;

    if (dev == 0 || dev->drv_static == 0)
        return 0;
    d = (Q9_ScfDrvDispatch *)dev->drv_static;
    if (d->magic != Q9_SCFDRV_MAGIC && d->magic != Q9_SCFDRV_STATUS_MAGIC &&
        d->magic != Q9_SCFDRV_EXCLUSIVE_MAGIC)
        return 0;
    return d;
}

static unsigned emit_byte(void *context, uint8_t c)
{
    Q9_DevList *dev = context;
    Q9_ScfDrvDispatch *driver = dev->drv_static;
    return driver->write_byte((void *)(uintptr_t)dev->drv_globals, dev, c);
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_attach
// Description:  Initialize the driver on first attach of a device.
// Parameter:    Q9_DevList *dev                  device table entry
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_attach(Q9_DevList *dev)
{
    Q9_ScfDrvDispatch *drv;
    uint32_t err;

    if (dev == 0 || dev->drv_module == 0 || dev->drv_static == 0)
        return Q9_ERR_UNKSVC;
    drv = (Q9_ScfDrvDispatch *)dev->drv_static;
    if (drv->magic != Q9_SCFDRV_MAGIC && drv->magic != Q9_SCFDRV_STATUS_MAGIC &&
        drv->magic != Q9_SCFDRV_EXCLUSIVE_MAGIC) {
        err = q9scfx_drv_initcall((uint8_t *)dev->drv_module + dev->drv_module->exec,
                                  (void *)(uintptr_t)dev->drv_globals);
        if (err != Q9_ERR_OK)
            return err;
    }
    drv = drv_dispatch(dev);
    if (drv == 0)
        return Q9_ERR_UNKSVC;
    if (dev->intended_users > 1U && drv->magic == Q9_SCFDRV_EXCLUSIVE_MAGIC)
        return Q9_ERR_DEVBSY;
    if (dev->intended_users == 1U && drv->init != 0)
        return drv->init((void *)(uintptr_t)dev->drv_globals, dev);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_detach
// Description:  Terminate the driver on the last detach of a device.
// Parameter:    Q9_DevList *dev                  device table entry
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_detach(Q9_DevList *dev)
{
    Q9_ScfDrvDispatch *drv = drv_dispatch(dev);

    if (drv != 0 && dev->intended_users <= 1U && drv->term != 0)
        return drv->term((void *)(uintptr_t)dev->drv_globals, dev);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_open
// Description:  Initialize SCF path options for a newly opened path descriptor.
// Parameter:    Q9SCFX_PathDesc *pd              path descriptor
// Return:       uint32_t                         Q9_ERR_OK
//-------------------------------------------------------------------------------------------------
static uint32_t scf_open(Q9SCFX_PathDesc *pd)
{
    const Q9_ModuleHeader *m = pd->com.dev->desc_module;
    if (!m || pd->com.dev->pd_size < offsetof(Q9SCFX_PathDesc,preset) || m->exec > m->size ||
        m->size - m->exec < sizeof(Q9_DevDesc) + sizeof(pd->options) + sizeof(pd->unit))
        return Q9_ERR_PARAM;
    const uint8_t *data = (const uint8_t *)m + m->exec + sizeof(Q9_DevDesc);
    copy(&pd->options, data, sizeof(pd->options));
    copy(&pd->unit, data + sizeof(pd->options), sizeof(pd->unit));
    if (!q9a_scf_options_valid(&pd->options, &pd->unit)) return Q9_ERR_PARAM;
    scf_open_options(&pd->options, &pd->options, &pd->unit);
    if (pd->com.dev->pd_size >= sizeof(*pd)) pd->com.input_status = Q9A_SS_PRELOAD;
    pd->com.state |= Q9_PD_LAST_CLOSE | Q9_PD_DEVICE_READ;
    pd->skip_lf = 0;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
struct scf_source { Q9SCFX_PathDesc *pd; Q9_ScfDrvDispatch *drv; };

static int input_byte(void *ctx, enum scf_action *action)
{
    struct scf_source *source = ctx;
    Q9_DevList *dev = source->pd->com.dev;
    int c = source->drv->read_byte((void *)(uintptr_t)dev->drv_globals, dev);
    return scf_character(&source->pd->options,c,action);
}

/* Q$Send defers delivery until IOMan has released the input lock. */
static uint32_t interrupt_reader(Q9SCFX_PathDesc *pd, unsigned reader, unsigned signal)
{
    uint8_t b[Q9X_PB_MAXSIZE] = {0};
    pd->skip_lf = 0;
    q9_putle16(b,Q9_PB_CODE,Q9_SVC_SEND);
    q9_putle16(b,Q9_PB_EDITION,1);
    q9_putle32(b,Q9_PB_PARAM_SIZE,sizeof(b));
    q9_putle32(b,Q9X_SEND_PROCID,reader);
    q9_putle32(b,Q9X_SEND_SIGNAL,signal);
    uint32_t error = q9scfx_kcall(b);
    return error ? error : Q9_ERR_USIGP;
}

static uint32_t scf_read(uint8_t *block, Q9SCFX_PathDesc *pd, int line)
{
    Q9_DevList *dev = pd->com.dev;
    Q9_ScfDrvDispatch *drv = drv_dispatch(dev);
    uint8_t *buf = (uint8_t *)(uintptr_t)q9_getle32(block,Q9_IO_READ_BUFFER);
    unsigned reader = pd->com.cur_process;
    unsigned want = q9_getle32(block,Q9_IO_READ_COUNT), got = 0;
    if (!(pd->com.mode & MODE_READ)) return Q9_ERR_BMODE;
    if (!drv || !drv->read_byte) return Q9_ERR_UNKSVC;
    struct scf_stream stream = scf_stream_for(&pd->options,dev,drv->write_byte ? emit_byte : 0);
    struct scf_source source = {pd,drv};
    int result;
    if (pd->com.input_status && pd->com.continued && pd->preset.breaks) {
        uint8_t escape = 0;
        int more = 0;
        if (!line || want < 255) return Q9_ERR_PARAM;
        do {
            result = line_input(&source,input_byte,&stream,&pd->skip_lf,&pd->preset,&escape,&more);
            if (result == Q9_SCFDRV_EOF) result = -Q9_ERR_EOF;
            if (result != Q9_SCFDRV_AGAIN) break;
            if (sleep_tick()) { result = -Q9_ERR_USIGP; break; }
        } while (1);
        pd->preset.breaks = 0;
        if (result > 0) copy(buf,pd->preset.text,result);
        q9_putle32(block,Q9_IO_READ_COUNT,result > 0 ? result : 0);
        if (scf_signal(result)) return interrupt_reader(pd,reader,scf_signal(result));
        if (more) return Q9_FM_MORE;
        return result < 0 ? (uint32_t)-result : Q9_ERR_OK;
    }
    unsigned cursor = 0;
    stream.cursor = &cursor;
    while ((result = scf_input(&source,input_byte,line ? &stream : 0,&pd->skip_lf,
                               buf,&got,want,want,0)) == Q9_SCFDRV_AGAIN && (line || !got)) {
        if (sleep_tick()) {
            q9_putle32(block,Q9_IO_READ_COUNT,0);
            return Q9_ERR_USIGP;
        }
    }
    unsigned signal = scf_signal(result);
    q9_putle32(block,Q9_IO_READ_COUNT,signal ? 0 : got);
    if (signal) return interrupt_reader(pd,reader,signal);
    return want && !got ? Q9_ERR_EOF : Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_write
// Description:  Binary or line-oriented write (Q$Write / Q$WritLn).
// Parameter:    uint8_t *block                   Q9_IO_WRITE / Q9_IO_WRITLN block
//               Q9SCFX_PathDesc *pd              path descriptor
//               int line_mode                    1 for Q$WritLn, 0 for Q$Write
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_write(uint8_t *block, Q9SCFX_PathDesc *pd, int line_mode)
{
    Q9_DevList *dev = pd->com.dev;
    Q9_ScfDrvDispatch *drv = drv_dispatch(dev);
    const uint8_t *buf = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_WRITE_BUFFER);
    uint32_t want = q9_getle32(block, Q9_IO_WRITE_COUNT);
    unsigned sent = 0U;

    if ((pd->com.mode & MODE_WRITE) == 0U)
        return Q9_ERR_BMODE;
    if (drv == 0 || drv->write_byte == 0)
        return Q9_ERR_UNKSVC;
    struct scf_stream stream = scf_stream_for(&pd->options,dev,emit_byte);
    unsigned error = scf_output(&stream, buf, want, line_mode, &sent);
    q9_putle32(block, Q9_IO_WRITE_COUNT, sent);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_getstat
// Description:  Handle Q$GetStt codes SS_Opt, SS_Ready, SS_EOF and SS_DevNm.
// Parameter:    uint8_t *block                   Q9_IO_GETSTAT parameter block
//               Q9SCFX_PathDesc *pd              path descriptor
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_getstat(uint8_t *block, Q9SCFX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_GETSTAT_CODE);
    uint8_t *param = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM);
    Q9_DevList *dev = pd->com.dev;
    Q9_ScfDrvDispatch *drv = drv_dispatch(dev);
    uint32_t i;

    const struct q9a_scf_path_options *o = &pd->options;
    if (code == Q9A_SS_SCFOPT) {
        if (!param) return Q9_ERR_PARAM;
        copy(param,o,sizeof(*o));
        return 0;
    }
    if (code == SS_OPT) {
        if (!param) return Q9_ERR_PARAM;
        for (i=0;i<OPT_BLOCK_LEN;i++) param[i]=0;
        param[1]=o->pd_case; param[2]=o->pd_backsp; param[3]=o->pd_delete;
        param[4]=o->pd_echo; param[5]=o->pd_alf; param[6]=o->pd_nulls;
        param[7]=o->pd_pause; param[8]=o->pd_page;
        param[12]=o->pd_bspch; param[14]=o->pd_eorch; param[15]=o->pd_eofch;
        param[16]=o->pd_intr; param[17]=o->pd_quit;
        for (i=0;i<31;i++) if (o->pd_inmap[i].func_code==Q9A_EDIT_DELINE) param[13]=i+1;
        return 0;
    }
    if (code == SS_READY) {
        int32_t n = (drv != 0 && drv->ready_count != 0)
            ? drv->ready_count((void *)(uintptr_t)dev->drv_globals, dev) : 0;
        if (n <= 0)
            return Q9_ERR_NOTRDY;
        if (param != 0)
            q9_putle32(param, 0U, (uint32_t)n);
        return Q9_ERR_OK;
    }
    if (code == SS_EOF) {
        int32_t n = (drv != 0 && drv->ready_count != 0)
            ? drv->ready_count((void *)(uintptr_t)dev->drv_globals, dev) : 0;
        return (n == Q9_SCFDRV_EOF) ? Q9_ERR_EOF : Q9_ERR_OK;
    }
    if (code == SS_DEVNM) {
        const char *name;
        if (param == 0 || dev == 0 || dev->desc_module == 0)
            return Q9_ERR_PARAM;
        name = (const char *)dev->desc_module + dev->desc_module->name;
        for (i = 0U; i < 31U && name[i] != '\0'; ++i)
            param[i] = (uint8_t)name[i];
        param[i] = 0U;
        return Q9_ERR_OK;
    }
    if (drv && (drv->magic == Q9_SCFDRV_STATUS_MAGIC || drv->magic == Q9_SCFDRV_EXCLUSIVE_MAGIC))
        return ((Q9_ScfDrvStatus *)drv)->getstat((void *)(uintptr_t)dev->drv_globals,
                                                 dev, code, param);
    return Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_setstat
// Description:  Handle Q$SetStt code SS_Opt.
// Parameter:    uint8_t *block                   Q9_IO_SETSTAT parameter block
//               Q9SCFX_PathDesc *pd              path descriptor
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_setstat(uint8_t *block, Q9SCFX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_SETSTAT_CODE);
    const uint8_t *param = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_SETSTAT_PARAM);

    if (code == Q9A_SS_PRELOAD) {
        if (!pd->com.input_status) return Q9_ERR_UNKSVC;
        if (!(pd->com.mode & MODE_READ)) return Q9_ERR_BMODE;
        if (!valid_preset((const void *)param)) return Q9_ERR_PARAM;
        copy(&pd->preset,param,sizeof(pd->preset));
        return pd->preset.breaks ? Q9_FM_MORE : Q9_ERR_OK;
    }
    if (pd->com.dev->lock_id && pd->com.dev->lock_id->owner)
        return Q9_ERR_DEVBSY;
    if (code == Q9A_SS_SCFOPT)
        return param ? -scf_set_options(&pd->options,&pd->unit,param) : Q9_ERR_PARAM;
    if (code == SS_OPT) {
        if (!param) return Q9_ERR_PARAM;
        struct q9a_scf_path_options o; copy(&o,&pd->options,sizeof(o));
        o.pd_case=param[1]; o.pd_backsp=param[2]; o.pd_delete=param[3];
        o.pd_echo=param[4]; o.pd_alf=param[5]; o.pd_nulls=param[6];
        o.pd_pause=param[7]; o.pd_page=param[8];
        o.pd_intr=param[16]; o.pd_quit=param[17];
        unsigned keys[]={param[12],param[13],param[15]};
        unsigned codes[]={Q9A_EDIT_DELCHRL,Q9A_EDIT_DELINE,Q9A_EDIT_ENDOFILE};
        unsigned old[]={o.pd_bspch,0,o.pd_eofch};
        for (unsigned i=0;i<31;i++) if (o.pd_inmap[i].func_code==Q9A_EDIT_DELINE) old[1]=i+1;
        for (unsigned j=0;j<3;j++) {
            if (keys[j]==old[j]) continue;
            if (keys[j]>31) return Q9_ERR_PARAM;
            for (unsigned i=0;i<32;i++) if (o.pd_inmap[i].func_code==codes[j])
                o.pd_inmap[i]=(struct q9a_inmap){0};
            if (keys[j]) o.pd_inmap[keys[j]-1]=(struct q9a_inmap){Q9A_MAP_EDIT,codes[j],0,0};
        }
        o.pd_bspch=param[12]; o.pd_eofch=param[15];
        return -scf_set_options(&pd->options,&pd->unit,&o);
    }
    return Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9scfx_dispatch
// Description:  Main C dispatcher for all 16 file manager entries.
// Parameter:    Q9SCFX_State *st                 file manager static storage
//               uint32_t index                   Q9_FM_* index (0..15)
//               uint8_t *block                   caller parameter block
//               void *arg                        Q9_PathCom * or Q9_DevList *
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
uint32_t q9scfx_dispatch(Q9SCFX_State *st, uint32_t index, uint8_t *block, void *arg)
{
    (void)st;
    if (index == Q9_FM_ATTACH)
        return scf_attach((Q9_DevList *)arg);
    if (index == Q9_FM_DETACH)
        return scf_detach((Q9_DevList *)arg);
    if (index == Q9_FM_OPEN || index == Q9_FM_CREATE)
        return scf_open((Q9SCFX_PathDesc *)arg);
    if (index == Q9_FM_CLOSE || index == Q9_FM_DUP)
        return Q9_ERR_OK;
    if (index == Q9_FM_READ)
        return scf_read(block, (Q9SCFX_PathDesc *)arg,0);
    if (index == Q9_FM_READLN)
        return scf_read(block, (Q9SCFX_PathDesc *)arg,1);
    if (index == Q9_FM_WRITE)
        return scf_write(block, (Q9SCFX_PathDesc *)arg, 0);
    if (index == Q9_FM_WRITLN)
        return scf_write(block, (Q9SCFX_PathDesc *)arg, 1);
    if (index == Q9_FM_GETSTAT && q9_getle16(block, Q9_PB_CODE) == Q9_IO_GETPD) {
        // IOMan supplies a private record, never an application buffer.
        struct q9a_path_info *out = (void *)(uintptr_t)q9_getle32(block, Q9_IO_GETPD_BUFFER);
        q9_path_scf(out, &((Q9SCFX_PathDesc *)arg)->options);
        return Q9_ERR_OK;
    }
    if ((index == Q9_FM_GETSTAT || index == Q9_FM_SETSTAT) &&
        !(((Q9SCFX_PathDesc *)arg)->com.state & Q9_PD_SYSTATE)) {
        /* The current process owns the request. Validate the entire option
         * record before copying any bytes, including the legacy SS.Opt form. */
        uint16_t code = q9_getle16(block,Q9_IO_GETSTAT_CODE);
        if (code == Q9A_SS_PRELOAD || code == SS_OPT || code == Q9A_SS_SCFOPT || code == Q9A_SS_WSIZE) {
            uint8_t check[Q9X_PB_MAXSIZE] = {0};
            q9_putle16(check,Q9_PB_CODE,Q9_SVC_CHKMEM);
            q9_putle16(check,Q9_PB_EDITION,1);
            q9_putle32(check,Q9_PB_PARAM_SIZE,sizeof(check));
            q9_putle32(check,Q9X_CHKMEM_SIZE,code == Q9A_SS_PRELOAD ? sizeof(struct q9_scf_preset) :
                       code == SS_OPT ? OPT_BLOCK_LEN :
                       code == Q9A_SS_WSIZE ? 4U : sizeof(struct q9a_scf_path_options));
            q9_putle16(check,Q9X_CHKMEM_MODE,index == Q9_FM_GETSTAT ? 3 : 1);
            q9_putle32(check,Q9X_CHKMEM_ADDR,q9_getle32(block,Q9_IO_GETSTAT_PARAM));
            unsigned error = q9scfx_kcall(check);
            if (error) return error;
        }
    }
    if (index == Q9_FM_GETSTAT)
        return scf_getstat(block, (Q9SCFX_PathDesc *)arg);
    if (index == Q9_FM_SETSTAT)
        return scf_setstat(block, (Q9SCFX_PathDesc *)arg);
    return Q9_ERR_UNKSVC;
}
