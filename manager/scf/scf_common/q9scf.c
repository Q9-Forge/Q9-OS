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

#include "q9scf.h"
#include "stream.h"
#include "q9endian.h"
#include "q9iosvc_x86.h"
#include "q9k_svcnum.h"

#define ERR_OK          0U
#define ERR_BMODE       0xCBU       // bad mode
#define ERR_UNKSVC      0xD0U       // unknown service
#define ERR_EOF         0xD3U       // end of file
#define ERR_NOTRDY      0xF6U       // device not ready
#define ERR_PARAM       0xE1U       // bad parameter

#define MODE_READ       0x01U
#define MODE_WRITE      0x02U

#define SS_OPT          0x00U       // GetStat/SetStat: path options (32-byte option block)
#define SS_READY        0x01U       // GetStat: number of input bytes ready
#define SS_EOF          0x06U       // GetStat: end of file status
#define SS_DEVNM        0x0EU       // GetStat: device descriptor name

#define OPT_BLOCK_LEN   32U         // classic SCF option block size
#define CHAR_BS         0x08U
#define CHAR_LF         0x0AU
#define CHAR_CR         0x0DU
#define CHAR_DEL        0x7FU
#define CHAR_CTRL_D     0x04U
#define CHAR_CTRL_X     0x18U

//-------------------------------------------------------------------------------------------------
// Function:     get16 / get32 / put32
// Description:  Unaligned little-endian helpers for packed Q9 service parameter blocks.
// Parameter:    const uint8_t *p / uint8_t *p    block pointer
//               uint32_t off                     byte offset
// Return:       uint16_t / uint32_t / void
//-------------------------------------------------------------------------------------------------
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
    if (d->magic != Q9_SCFDRV_MAGIC && d->magic != Q9_SCFDRV_STATUS_MAGIC)
        return 0;
    return d;
}

static unsigned emit_byte(void *context, uint8_t c)
{
    Q9_DevList *dev = context;
    Q9_ScfDrvDispatch *driver = dev->drv_static;
    return driver->write_byte((void *)(uintptr_t)dev->drv_globals, dev, c);
}

static struct scf_stream stream_for(Q9SCFX_PathDesc *p, Q9_ScfDrvDispatch *driver)
{
    return (struct scf_stream){
        .eor = p->opt_eor, .upper = p->opt_case, .auto_lf = p->opt_alf,
        .echo = p->opt_echo && driver->write_byte, .backspace = CHAR_BS,
        .erase = p->opt_bs_erase, .context = p->com.dev, .emit = emit_byte
    };
}

static enum scf_action mapped(const Q9SCFX_PathDesc *p, uint8_t c)
{
    if (c == CHAR_LF) return SCF_END;
    if (p->opt_eof && c == p->opt_eof) return SCF_EOF;
    if (c == p->opt_bsp || c == CHAR_DEL) return SCF_BACK;
    if (p->opt_del && c == p->opt_del) return SCF_DELETE;
    return SCF_DATA;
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
        return ERR_UNKSVC;
    drv = (Q9_ScfDrvDispatch *)dev->drv_static;
    if (drv->magic != Q9_SCFDRV_MAGIC && drv->magic != Q9_SCFDRV_STATUS_MAGIC) {
        err = q9scfx_drv_initcall((uint8_t *)dev->drv_module + dev->drv_module->exec,
                                  (void *)(uintptr_t)dev->drv_globals);
        if (err != ERR_OK)
            return err;
    }
    drv = drv_dispatch(dev);
    if (drv == 0)
        return ERR_UNKSVC;
    if (dev->intended_users == 1U && drv->init != 0)
        return drv->init((void *)(uintptr_t)dev->drv_globals, dev);
    return ERR_OK;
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
    return ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_open
// Description:  Initialize SCF path options for a newly opened path descriptor.
// Parameter:    Q9SCFX_PathDesc *pd              path descriptor
// Return:       uint32_t                         ERR_OK
//-------------------------------------------------------------------------------------------------
static uint32_t scf_open(Q9SCFX_PathDesc *pd)
{
    pd->com.state |= Q9_PD_LAST_CLOSE;
    pd->opt_echo = 1U;
    pd->opt_alf = 1U;
    pd->opt_bs_erase = 1U;
    pd->opt_case = 0U;
    pd->opt_eor = CHAR_CR;
    pd->opt_bsp = CHAR_BS;
    pd->opt_del = CHAR_CTRL_X;
    pd->opt_eof = CHAR_CTRL_D;
    pd->skip_lf = 0U;
    return ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_read
// Description:  Binary read (Q$Read): read up to count bytes without line editing.
// Parameter:    uint8_t *block                   Q9_IO_READ parameter block
//               Q9SCFX_PathDesc *pd              path descriptor
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_read(uint8_t *block, Q9SCFX_PathDesc *pd)
{
    Q9_DevList *dev = pd->com.dev;
    Q9_ScfDrvDispatch *drv = drv_dispatch(dev);
    uint8_t *buf = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_READ_BUFFER);
    uint32_t want = q9_getle32(block, Q9_IO_READ_COUNT);
    unsigned got = 0U;

    if ((pd->com.mode & MODE_READ) == 0U)
        return ERR_BMODE;
    if (drv == 0 || drv->read_byte == 0)
        return ERR_UNKSVC;
    while (got < want) {
        int32_t c = drv->read_byte((void *)(uintptr_t)dev->drv_globals, dev);
        if (c == Q9_SCFDRV_EOF) {
            q9_putle32(block, Q9_IO_READ_COUNT, got);
            return got == 0U ? ERR_EOF : ERR_OK;
        }
        if (c == Q9_SCFDRV_AGAIN) {
            if (got > 0U)
                break;
            (void)sleep_tick();
            continue;
        }
        buf[got++] = (uint8_t)c;
    }
    q9_putle32(block, Q9_IO_READ_COUNT, got);
    return ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scf_readln
// Description:  Line-oriented read (Q$ReadLn) with echo, backspace/delete editing, and CR/LF
//               normalization to pd->opt_eor (CR).
// Parameter:    uint8_t *block                   Q9_IO_READLN parameter block
//               Q9SCFX_PathDesc *pd              path descriptor
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t scf_readln(uint8_t *block, Q9SCFX_PathDesc *pd)
{
    Q9_DevList *dev = pd->com.dev;
    Q9_ScfDrvDispatch *drv = drv_dispatch(dev);
    uint8_t *buf = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_READLN_BUFFER);
    uint32_t want = q9_getle32(block, Q9_IO_READLN_COUNT);
    unsigned got = 0U;

    if ((pd->com.mode & MODE_READ) == 0U)
        return ERR_BMODE;
    if (drv == 0 || drv->read_byte == 0)
        return ERR_UNKSVC;
    if (want == 0U) {
        q9_putle32(block, Q9_IO_READLN_COUNT, 0U);
        return ERR_OK;
    }

    struct scf_stream stream = stream_for(pd, drv);
    for (;;) {
        int32_t c = drv->read_byte((void *)(uintptr_t)dev->drv_globals, dev);
        if (c == Q9_SCFDRV_AGAIN) {
            (void)sleep_tick();
            continue;
        }
        if (c == Q9_SCFDRV_EOF) break;
        if (scf_edit(&stream, c, mapped(pd,c), &pd->skip_lf, buf, &got, want, want, 0) != SCF_MORE)
            break;
    }
    q9_putle32(block, Q9_IO_READLN_COUNT, got);
    return got ? ERR_OK : ERR_EOF;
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
        return ERR_BMODE;
    if (drv == 0 || drv->write_byte == 0)
        return ERR_UNKSVC;
    struct scf_stream stream = stream_for(pd, drv);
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

    if (code == SS_OPT) {
        if (param == 0)
            return ERR_PARAM;
        for (i = 0U; i < OPT_BLOCK_LEN; ++i)
            param[i] = 0U;
        param[0] = (uint8_t)Q9_DT_SCF;
        param[1] = pd->opt_case;
        param[2] = pd->opt_bs_erase;
        param[4] = pd->opt_echo;
        param[5] = pd->opt_alf;
        param[12] = pd->opt_bsp;
        param[13] = pd->opt_del;
        param[14] = pd->opt_eor;
        param[15] = pd->opt_eof;
        return ERR_OK;
    }
    if (code == SS_READY) {
        int32_t n = (drv != 0 && drv->ready_count != 0)
            ? drv->ready_count((void *)(uintptr_t)dev->drv_globals, dev) : 0;
        if (n <= 0)
            return ERR_NOTRDY;
        if (param != 0)
            q9_putle32(param, 0U, (uint32_t)n);
        return ERR_OK;
    }
    if (code == SS_EOF) {
        int32_t n = (drv != 0 && drv->ready_count != 0)
            ? drv->ready_count((void *)(uintptr_t)dev->drv_globals, dev) : 0;
        return (n == Q9_SCFDRV_EOF) ? ERR_EOF : ERR_OK;
    }
    if (code == SS_DEVNM) {
        const char *name;
        if (param == 0 || dev == 0 || dev->desc_module == 0)
            return ERR_PARAM;
        name = (const char *)dev->desc_module + dev->desc_module->name;
        for (i = 0U; i < 31U && name[i] != '\0'; ++i)
            param[i] = (uint8_t)name[i];
        param[i] = 0U;
        return ERR_OK;
    }
    if (drv && drv->magic == Q9_SCFDRV_STATUS_MAGIC)
        return ((Q9_ScfDrvStatus *)drv)->getstat((void *)(uintptr_t)dev->drv_globals,
                                                 dev, code, param);
    return ERR_UNKSVC;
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

    if (code == SS_OPT) {
        if (param == 0)
            return ERR_PARAM;
        pd->opt_case = param[1] ? 1U : 0U;
        pd->opt_bs_erase = param[2] ? 1U : 0U;
        pd->opt_echo = param[4] ? 1U : 0U;
        pd->opt_alf = param[5] ? 1U : 0U;
        if (param[12] != 0U)
            pd->opt_bsp = param[12];
        pd->opt_del = param[13];
        if (param[14] != 0U)
            pd->opt_eor = param[14];
        pd->opt_eof = param[15];
        return ERR_OK;
    }
    return ERR_UNKSVC;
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
        return ERR_OK;
    if (index == Q9_FM_READ)
        return scf_read(block, (Q9SCFX_PathDesc *)arg);
    if (index == Q9_FM_READLN)
        return scf_readln(block, (Q9SCFX_PathDesc *)arg);
    if (index == Q9_FM_WRITE)
        return scf_write(block, (Q9SCFX_PathDesc *)arg, 0);
    if (index == Q9_FM_WRITLN)
        return scf_write(block, (Q9SCFX_PathDesc *)arg, 1);
    if (index == Q9_FM_GETSTAT)
        return scf_getstat(block, (Q9SCFX_PathDesc *)arg);
    if (index == Q9_FM_SETSTAT)
        return scf_setstat(block, (Q9SCFX_PathDesc *)arg);
    return ERR_UNKSVC;
}
