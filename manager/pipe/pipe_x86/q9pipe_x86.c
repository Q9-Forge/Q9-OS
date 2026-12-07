//-------------------------------------------------------------------------------------------------
// File:         q9pipe_x86.c
//
// Description:  x86 Pipe File Manager (module "pipeman"): implements anonymous (/pipe) and named
//               (/pipe/<name>) in-memory FIFO pipes with blocking Read/ReadLn/Write/WritLn,
//               writer-close EOF detection, SS_Ready/SS_EOF/SS_Opt/SS_DevNm GetStat, and clean
//               channel reclamation on final Close. Position-independent code without globals.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9pipe_x86.h"
#include "q9iosvc_x86.h"
#include "q9x86_svcnum.h"

#define ERR_OK          0U
#define ERR_BMODE       0xCBU
#define ERR_MEMFUL      0xCFU
#define ERR_UNKSVC      0xD0U
#define ERR_EOF         0xD3U
#define ERR_PARAM       0xE1U
#define ERR_NOTRDY      0xF6U

#define MODE_READ       0x01U
#define MODE_WRITE      0x02U

#define SS_OPT          0x00U
#define SS_READY        0x01U
#define SS_EOF          0x06U
#define SS_DEVNM        0x0EU

#pragma GCC visibility push(hidden)

static uint16_t get16(const uint8_t *p, uint32_t off)
{
    return (uint16_t)(p[off] | ((uint16_t)p[off + 1U] << 8));
}

static uint32_t get32(const uint8_t *p, uint32_t off)
{
    return (uint32_t)get16(p, off) | ((uint32_t)get16(p, off + 2U) << 16);
}

static void put16(uint8_t *p, uint32_t off, uint16_t v)
{
    p[off + 0U] = (uint8_t)(v & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put32(uint8_t *p, uint32_t off, uint32_t v)
{
    p[off + 0U] = (uint8_t)(v & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 2U] = (uint8_t)((v >> 16) & 0xFFU);
    p[off + 3U] = (uint8_t)((v >> 24) & 0xFFU);
}

static void zero_mem(void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t i;

    for (i = 0U; i < n; ++i)
        p[i] = 0U;
}

static void *kalloc(uint32_t size)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    zero_mem(b, sizeof(b));
    put16(b, Q9_PB_CODE, Q9_SVC_SRQMEM);
    put16(b, Q9_PB_EDITION, 1U);
    put32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    put32(b, Q9X_MEM_SIZE, size);
    if (q9pipex_kcall(b) != ERR_OK)
        return 0;
    return (void *)(uintptr_t)get32(b, Q9X_MEM_PTR);
}

static void kfree(void *ptr, uint32_t size)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    if (ptr == 0 || size == 0U)
        return;
    zero_mem(b, sizeof(b));
    put16(b, Q9_PB_CODE, Q9_SVC_SRTMEM);
    put16(b, Q9_PB_EDITION, 1U);
    put32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    put32(b, Q9X_MEM_PTR, (uint32_t)(uintptr_t)ptr);
    put32(b, Q9X_MEM_SIZE, size);
    (void)q9pipex_kcall(b);
}

static void sleep_tick(void)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    zero_mem(b, sizeof(b));
    put16(b, Q9_PB_CODE, Q9_SVC_SLEEP);
    put16(b, Q9_PB_EDITION, 1U);
    put32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    put32(b, Q9X_SLEEP_TICKS, 1U);
    (void)q9pipex_kcall(b);
}

static int name_eq(const char *a, const char *b)
{
    uint32_t i = 0U;

    while (a[i] != '\0' && b[i] != '\0') {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return 0;
        ++i;
    }
    return a[i] == b[i];
}

// Extract optional pipe channel name after "/pipe/". Returns "" for anonymous "/pipe".
static void extract_pipe_name(const char *full, char *out, uint32_t max)
{
    const char *p = full;
    uint32_t i = 0U;

    out[0] = '\0';
    if (p == 0)
        return;
    if (*p == '/') {
        ++p;
        while (*p != '\0' && *p != '/')
            ++p;
        if (*p == '/')
            ++p;
    }
    while (*p != '\0' && *p != '/' && i + 1U < max)
        out[i++] = *p++;
    out[i] = '\0';
}

static uint32_t pipe_open(Q9PIPEX_State *st, Q9PIPEX_PathDesc *pd)
{
    char cname[Q9PIPEX_NAME_MAX];
    Q9PIPEX_Chan *ch = 0;
    uint32_t i;
    int free_slot = -1;

    extract_pipe_name((const char *)pd->com.name, cname, sizeof(cname));
    if (cname[0] != '\0') {
        for (i = 0U; i < Q9PIPEX_MAX_CHANS; ++i) {
            if (st->chans[i] != 0 && st->chans[i]->named &&
                name_eq(st->chans[i]->name, cname)) {
                ch = st->chans[i];
                break;
            }
            if (st->chans[i] == 0 && free_slot < 0)
                free_slot = (int)i;
        }
    } else {
        for (i = 0U; i < Q9PIPEX_MAX_CHANS; ++i) {
            if (st->chans[i] == 0) {
                free_slot = (int)i;
                break;
            }
        }
    }

    if (ch == 0) {
        if (free_slot < 0)
            return ERR_MEMFUL;
        ch = (Q9PIPEX_Chan *)kalloc(sizeof(Q9PIPEX_Chan));
        if (ch == 0)
            return ERR_MEMFUL;
        zero_mem(ch, sizeof(Q9PIPEX_Chan));
        if (cname[0] != '\0') {
            ch->named = 1U;
            for (i = 0U; cname[i] != '\0' && i + 1U < Q9PIPEX_NAME_MAX; ++i)
                ch->name[i] = cname[i];
            ch->name[i] = '\0';
        }
        st->chans[free_slot] = ch;
    }

    pd->chan = ch;
    pd->is_reader = ((pd->com.mode & MODE_READ) != 0U) ? 1U : 0U;
    pd->is_writer = ((pd->com.mode & MODE_WRITE) != 0U) ? 1U : 0U;
    if (pd->is_reader)
        ++ch->readers;
    if (pd->is_writer)
        ++ch->writers;
    return ERR_OK;
}

static uint32_t pipe_close(Q9PIPEX_State *st, Q9PIPEX_PathDesc *pd)
{
    Q9PIPEX_Chan *ch = pd->chan;
    uint32_t i;

    // Only decrement channel refcounts when the last image of this path closes.
    if (pd->com.open_count > 0U || ch == 0)
        return ERR_OK;
    if (pd->is_reader && ch->readers > 0U)
        --ch->readers;
    if (pd->is_writer && ch->writers > 0U)
        --ch->writers;
    pd->chan = 0;

    if (ch->readers == 0U && ch->writers == 0U) {
        for (i = 0U; i < Q9PIPEX_MAX_CHANS; ++i) {
            if (st->chans[i] == ch) {
                st->chans[i] = 0;
                break;
            }
        }
        kfree(ch, sizeof(Q9PIPEX_Chan));
    }
    return ERR_OK;
}

static uint32_t pipe_read(uint8_t *block, Q9PIPEX_PathDesc *pd, int line_mode)
{
    Q9PIPEX_Chan *ch = pd->chan;
    uint8_t *buf = (uint8_t *)(uintptr_t)get32(block, Q9_IO_READ_BUFFER);
    uint32_t want = get32(block, Q9_IO_READ_COUNT);
    uint32_t got = 0U;

    if ((pd->com.mode & MODE_READ) == 0U)
        return ERR_BMODE;
    if (ch == 0)
        return ERR_EOF;

    while (got < want) {
        if (ch->count == 0U) {
            if (got > 0U)
                break;
            // Named pipe EOF when all writers closed; anonymous pipe EOF when only 1 user left.
            if (ch->named ? (ch->writers == 0U) : (pd->com.open_count <= 1U)) {
                put32(block, Q9_IO_READ_COUNT, 0U);
                return ERR_EOF;
            }
            sleep_tick();
            continue;
        }
        {
            uint8_t b = ch->buf[ch->tail];
            ch->tail = (ch->tail + 1U) % Q9PIPEX_BUF_SIZE;
            --ch->count;
            buf[got++] = b;
            if (line_mode && (b == '\r' || b == '\n'))
                break;
        }
    }
    put32(block, Q9_IO_READ_COUNT, got);
    return ERR_OK;
}

static uint32_t pipe_write(uint8_t *block, Q9PIPEX_PathDesc *pd, int line_mode)
{
    Q9PIPEX_Chan *ch = pd->chan;
    const uint8_t *buf = (const uint8_t *)(uintptr_t)get32(block, Q9_IO_WRITE_BUFFER);
    uint32_t want = get32(block, Q9_IO_WRITE_COUNT);
    uint32_t sent = 0U;

    if ((pd->com.mode & MODE_WRITE) == 0U)
        return ERR_BMODE;
    if (ch == 0)
        return ERR_EOF;

    while (sent < want) {
        uint8_t b = buf[sent];
        while (ch->count >= Q9PIPEX_BUF_SIZE) {
            if (ch->named && ch->readers == 0U) {
                put32(block, Q9_IO_WRITE_COUNT, sent);
                return ERR_EOF;
            }
            sleep_tick();
        }
        ch->buf[ch->head] = b;
        ch->head = (ch->head + 1U) % Q9PIPEX_BUF_SIZE;
        ++ch->count;
        ++sent;
        if (line_mode && (b == '\r' || b == '\n'))
            break;
    }
    put32(block, Q9_IO_WRITE_COUNT, sent);
    return ERR_OK;
}

static uint32_t pipe_getstat(uint8_t *block, Q9PIPEX_PathDesc *pd)
{
    uint16_t code = get16(block, Q9_IO_GETSTAT_CODE);
    uint8_t *param = (uint8_t *)(uintptr_t)get32(block, Q9_IO_GETSTAT_PARAM);
    Q9PIPEX_Chan *ch = pd->chan;
    uint32_t i;

    if (code == SS_OPT) {
        if (param == 0)
            return ERR_PARAM;
        zero_mem(param, 32U);
        param[0] = (uint8_t)Q9_DT_PIPE;
        return ERR_OK;
    }
    if (code == SS_READY) {
        if (ch == 0 || ch->count == 0U)
            return ERR_NOTRDY;
        if (param != 0)
            put32(param, 0U, ch->count);
        return ERR_OK;
    }
    if (code == SS_EOF) {
        if (ch == 0)
            return ERR_EOF;
        if (ch->count == 0U && (ch->named ? (ch->writers == 0U) : (pd->com.open_count <= 1U)))
            return ERR_EOF;
        return ERR_OK;
    }
    if (code == SS_DEVNM) {
        const char *name;
        if (param == 0 || pd->com.dev == 0 || pd->com.dev->desc_module == 0)
            return ERR_PARAM;
        name = (const char *)pd->com.dev->desc_module + pd->com.dev->desc_module->name;
        for (i = 0U; i < 31U && name[i] != '\0'; ++i)
            param[i] = (uint8_t)name[i];
        param[i] = 0U;
        return ERR_OK;
    }
    return ERR_UNKSVC;
}

uint32_t q9pipex_dispatch(Q9PIPEX_State *st, uint32_t index, uint8_t *block, void *arg)
{
    if (index == Q9_FM_ATTACH || index == Q9_FM_DETACH || index == Q9_FM_DUP)
        return ERR_OK;
    if (index == Q9_FM_OPEN || index == Q9_FM_CREATE)
        return pipe_open(st, (Q9PIPEX_PathDesc *)arg);
    if (index == Q9_FM_CLOSE)
        return pipe_close(st, (Q9PIPEX_PathDesc *)arg);
    if (index == Q9_FM_READ)
        return pipe_read(block, (Q9PIPEX_PathDesc *)arg, 0);
    if (index == Q9_FM_READLN)
        return pipe_read(block, (Q9PIPEX_PathDesc *)arg, 1);
    if (index == Q9_FM_WRITE)
        return pipe_write(block, (Q9PIPEX_PathDesc *)arg, 0);
    if (index == Q9_FM_WRITLN)
        return pipe_write(block, (Q9PIPEX_PathDesc *)arg, 1);
    if (index == Q9_FM_GETSTAT)
        return pipe_getstat(block, (Q9PIPEX_PathDesc *)arg);
    return ERR_UNKSVC;
}

#pragma GCC visibility pop
