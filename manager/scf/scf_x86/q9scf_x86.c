//-------------------------------------------------------------------------------------------------
// File:         q9scf_x86.c
//
// Description:  x86 Sequential Character File Manager (module "scf"): handles Attach, Detach,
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

#include "q9scf_x86.h"
#include "q9iosvc_x86.h"
#include "q9x86_svcnum.h"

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
static uint16_t get16(const uint8_t *p, uint32_t off)
{
    return (uint16_t)(p[off] | ((uint16_t)p[off + 1U] << 8));
}

static uint32_t get32(const uint8_t *p, uint32_t off)
{
    return (uint32_t)get16(p, off) | ((uint32_t)get16(p, off + 2U) << 16);
}

static void put32(uint8_t *p, uint32_t off, uint32_t v)
{
    p[off + 0U] = (uint8_t)(v & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 2U] = (uint8_t)((v >> 16) & 0xFFU);
    p[off + 3U] = (uint8_t)((v >> 24) & 0xFFU);
}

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
    put32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    put32(b, Q9X_SLEEP_TICKS, 1U);
    (void)q9scfx_kcall(b);
    return get32(b, Q9X_SLEEP_SIGNAL);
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
    if (d->magic != Q9_SCFDRV_MAGIC)
        return 0;
    return d;
}

//-------------------------------------------------------------------------------------------------
// Function:     write_cooked
// Description:  Write one byte with optional case conversion and auto-LF after CR.
// Parameter:    Q9_ScfDrvDispatch *drv           driver dispatch
//               Q9_DevList *dev                  device
//               Q9SCFX_PathDesc *pd              path descriptor
//               uint8_t ch                       character to write
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t write_cooked(Q9_ScfDrvDispatch *drv, Q9_DevList *dev,
                             Q9SCFX_PathDesc *pd, uint8_t ch)
{
    uint32_t err;

    if (pd->opt_case && ch >= (uint8_t)'a' && ch <= (uint8_t)'z')
        ch = (uint8_t)(ch - (uint8_t)('a' - 'A'));
    err = drv->write_byte((void *)(uintptr_t)dev->drv_globals, dev, ch);
    if (err != ERR_OK)
        return err;
    if (ch == pd->opt_eor && pd->opt_alf)
        err = drv->write_byte((void *)(uintptr_t)dev->drv_globals, dev, CHAR_LF);
    return err;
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
    if (drv->magic != Q9_SCFDRV_MAGIC) {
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
    uint8_t *buf = (uint8_t *)(uintptr_t)get32(block, Q9_IO_READ_BUFFER);
    uint32_t want = get32(block, Q9_IO_READ_COUNT);
    uint32_t got = 0U;

    if ((pd->com.mode & MODE_READ) == 0U)
        return ERR_BMODE;
    if (drv == 0 || drv->read_byte == 0)
        return ERR_UNKSVC;
    while (got < want) {
        int32_t c = drv->read_byte((void *)(uintptr_t)dev->drv_globals, dev);
        if (c == Q9_SCFDRV_EOF) {
            put32(block, Q9_IO_READ_COUNT, got);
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
    put32(block, Q9_IO_READ_COUNT, got);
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
    uint8_t *buf = (uint8_t *)(uintptr_t)get32(block, Q9_IO_READLN_BUFFER);
    uint32_t want = get32(block, Q9_IO_READLN_COUNT);
    uint32_t got = 0U;

    if ((pd->com.mode & MODE_READ) == 0U)
        return ERR_BMODE;
    if (drv == 0 || drv->read_byte == 0)
        return ERR_UNKSVC;
    if (want == 0U) {
        put32(block, Q9_IO_READLN_COUNT, 0U);
        return ERR_OK;
    }

    for (;;) {
        int32_t c = drv->read_byte((void *)(uintptr_t)dev->drv_globals, dev);
        uint8_t ch;

        if (c == Q9_SCFDRV_EOF) {
            put32(block, Q9_IO_READLN_COUNT, got);
            return got == 0U ? ERR_EOF : ERR_OK;
        }
        if (c == Q9_SCFDRV_AGAIN) {
            (void)sleep_tick();
            continue;
        }
        ch = (uint8_t)c;

        // Swallow LF immediately following a CR (CRLF line endings from host terminal/pipe).
        if (pd->skip_lf) {
            pd->skip_lf = 0U;
            if (ch == CHAR_LF)
                continue;
        }
        if (ch == CHAR_CR) {
            pd->skip_lf = 1U;
        } else if (ch == CHAR_LF) {
            ch = pd->opt_eor;
        }

        // EOF on empty line (Ctrl-D).
        if (pd->opt_eof != 0U && ch == pd->opt_eof && got == 0U) {
            put32(block, Q9_IO_READLN_COUNT, 0U);
            return ERR_EOF;
        }

        // Backspace / DEL editing.
        if (ch == pd->opt_bsp || ch == CHAR_DEL) {
            if (got > 0U) {
                --got;
                if (pd->opt_echo && drv->write_byte != 0) {
                    (void)drv->write_byte((void *)(uintptr_t)dev->drv_globals, dev, CHAR_BS);
                    if (pd->opt_bs_erase) {
                        (void)drv->write_byte((void *)(uintptr_t)dev->drv_globals, dev, (uint8_t)' ');
                        (void)drv->write_byte((void *)(uintptr_t)dev->drv_globals, dev, CHAR_BS);
                    }
                }
            }
            continue;
        }

        // Line delete (Ctrl-X).
        if (pd->opt_del != 0U && ch == pd->opt_del) {
            if (got > 0U) {
                got = 0U;
                if (pd->opt_echo && drv->write_byte != 0)
                    (void)write_cooked(drv, dev, pd, pd->opt_eor);
            }
            continue;
        }

        if (pd->opt_case && ch >= (uint8_t)'a' && ch <= (uint8_t)'z')
            ch = (uint8_t)(ch - (uint8_t)('a' - 'A'));

        buf[got++] = ch;
        if (pd->opt_echo && drv->write_byte != 0)
            (void)write_cooked(drv, dev, pd, ch);
        if (ch == pd->opt_eor || got >= want) {
            put32(block, Q9_IO_READLN_COUNT, got);
            return ERR_OK;
        }
    }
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
    const uint8_t *buf = (const uint8_t *)(uintptr_t)get32(block, Q9_IO_WRITE_BUFFER);
    uint32_t want = get32(block, Q9_IO_WRITE_COUNT);
    uint32_t sent = 0U;

    if ((pd->com.mode & MODE_WRITE) == 0U)
        return ERR_BMODE;
    if (drv == 0 || drv->write_byte == 0)
        return ERR_UNKSVC;
    while (sent < want) {
        uint8_t ch = buf[sent];
        uint32_t err;

        if (line_mode)
            err = write_cooked(drv, dev, pd, ch);
        else
            err = drv->write_byte((void *)(uintptr_t)dev->drv_globals, dev, ch);
        if (err != ERR_OK) {
            put32(block, Q9_IO_WRITE_COUNT, sent);
            return err;
        }
        ++sent;
        if (line_mode && ch == pd->opt_eor)
            break;
    }
    put32(block, Q9_IO_WRITE_COUNT, sent);
    return ERR_OK;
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
    uint16_t code = get16(block, Q9_IO_GETSTAT_CODE);
    uint8_t *param = (uint8_t *)(uintptr_t)get32(block, Q9_IO_GETSTAT_PARAM);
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
            put32(param, 0U, (uint32_t)n);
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
    uint16_t code = get16(block, Q9_IO_SETSTAT_CODE);
    const uint8_t *param = (const uint8_t *)(uintptr_t)get32(block, Q9_IO_SETSTAT_PARAM);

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
