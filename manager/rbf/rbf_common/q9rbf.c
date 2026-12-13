//-------------------------------------------------------------------------------------------------
// File:         q9rbf.c
//
// Description:  shared Random Block File Manager (module "rbf"): implements standard Q9 RBF
//               on-disk format (LSN 0 identification sector, allocation bitmap at LSN 1..N,
//               512-byte file descriptors with 5-byte BE segment lists, 32-byte directory
//               entries with bit-7 terminated names). Supports Attach, Detach, Open, Create,
//               ChgDir, MakDir, Delete, Close, Dup, Read, ReadLn, Write, WritLn, Seek,
//               GetStat (SS_Opt, SS_Size, SS_Pos, SS_EOF, SS_DevNm) and SetStat (SS_Size).
//               Position-independent code without global variables.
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

#include "../../../include/q9errno.h"
#include "q9rbf.h"
#include "q9endian.h"
#include "q9iosvc_32.h"
#include "q9k_svcnum.h"

#define MODE_READ       0x01U
#define MODE_WRITE      0x02U
#define MODE_EXEC       0x04U
#define MODE_DIR        0x80U

#define SS_OPT          0x00U
#define SS_SIZE         0x02U
#define SS_POS          0x05U
#define SS_EOF          0x06U
#define SS_DEVNM        0x0EU
#define SS_FD           0x0FU
#define SS_FDINF        0x20U
#define SS_RENAME       0x5139U /* two 64-byte leaf names */

#pragma GCC visibility push(hidden)

typedef Q9_DevList rbf_device;
static uint32_t sec_read(rbf_device *, uint32_t, uint8_t *);
static uint32_t sec_write(rbf_device *, uint32_t, const uint8_t *);
#include "volume.h"

static Q9_RbfDrvDispatch *drv_dispatch(Q9_DevList *dev)
{
    Q9_RbfDrvDispatch *d;

    if (dev == 0 || dev->drv_static == 0)
        return 0;
    d = (Q9_RbfDrvDispatch *)dev->drv_static;
    if (d->magic != Q9_RBFDRV_MAGIC && d->magic != Q9_RAWDRV_MAGIC)
        return 0;
    return d;
}

static uint32_t sec_read(Q9_DevList *dev, uint32_t lba, uint8_t *buf)
{
    Q9_RbfDrvDispatch *d = drv_dispatch(dev);

    if (d == 0 || d->read_sec == 0)
        return Q9_ERR_UNKSVC;
    return d->read_sec((void *)(uintptr_t)dev->drv_globals, dev, lba, buf);
}

static uint32_t sec_write(Q9_DevList *dev, uint32_t lba, const uint8_t *buf)
{
    Q9_RbfDrvDispatch *d = drv_dispatch(dev);

    if (d == 0 || d->write_sec == 0)
        return Q9_ERR_UNKSVC;
    return d->write_sec((void *)(uintptr_t)dev->drv_globals, dev, lba, buf);
}

// Parse path name into starting directory FD and remaining components.
// If want_parent != 0, stops at parent directory and outputs final component [leaf, leaf_len].
static uint32_t resolve_path(Q9RBFX_PathDesc *pd, int want_parent,
                             uint32_t *out_fd, const char **leaf, uint32_t *leaf_len)
{
    const char *p = (const char *)pd->com.name;
    uint32_t cur_fd;

    if (p == 0 || p[0] == '\0')
        return Q9_ERR_BPNAM;

    if (p[0] == '/') {
        // Absolute path: skip "/<devname>" and optional '/'.
        ++p;
        while (*p != '\0' && *p != '/')
            ++p;
        while (*p == '/')
            ++p;
        cur_fd = pd->dd_dir;
    } else if (pd->com.dir_path != 0) {
        const Q9RBFX_PathDesc *dpd = (const Q9RBFX_PathDesc *)pd->com.dir_path;
        cur_fd = dpd->fd_lsn;
    } else {
        cur_fd = pd->dd_dir;
    }

    return rbf_walk(pd->com.dev,cur_fd,p,want_parent,out_fd,leaf,leaf_len);
}

static uint32_t load_fd_into_pd(Q9RBFX_PathDesc *pd, uint32_t fd_lsn)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(pd->com.dev, fd_lsn, fd);

    if (err != Q9_ERR_OK)
        return err;
    pd->fd_lsn = fd_lsn;
    pd->fd_att = fd[0];
    pd->is_dir = ((fd[0] & Q9RBF_ATT_DIR) != 0U) ? 1U : 0U;
    pd->file_size = be32(fd, 0x09U);
    pd->file_pos = 0U;
    return Q9_ERR_OK;
}

static uint32_t rbf_attach(Q9_DevList *dev)
{
    Q9_RbfDrvDispatch *drv;
    uint32_t err;

    if (dev == 0 || dev->drv_module == 0 || dev->drv_static == 0)
        return Q9_ERR_UNKSVC;
    drv = (Q9_RbfDrvDispatch *)dev->drv_static;
    if (!drv_dispatch(dev)) {
        err = q9rbfx_drv_initcall((uint8_t *)dev->drv_module + dev->drv_module->exec,
                                  (void *)(uintptr_t)dev->drv_globals);
        if (err != Q9_ERR_OK)
            return err;
    }
    drv = drv_dispatch(dev);
    if (drv == 0)
        return Q9_ERR_UNKSVC;
    if (dev->intended_users == 1U && drv->init != 0)
        return drv->init((void *)(uintptr_t)dev->drv_globals, dev);
    return Q9_ERR_OK;
}

static uint32_t rbf_detach(Q9_DevList *dev)
{
    Q9_RbfDrvDispatch *drv = drv_dispatch(dev);

    if (drv != 0 && dev->intended_users <= 1U && drv->term != 0)
        return drv->term((void *)(uintptr_t)dev->drv_globals, dev);
    return Q9_ERR_OK;
}

static uint32_t rbf_open(Q9RBFX_PathDesc *pd, int require_dir)
{
    uint32_t fd_lsn = 0U;
    uint32_t err = read_vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir);

    if (err != Q9_ERR_OK)
        return err;
    err = resolve_path(pd, 0, &fd_lsn, 0, 0);
    if (err != Q9_ERR_OK)
        return err;
    err = load_fd_into_pd(pd, fd_lsn);
    if (err != Q9_ERR_OK)
        return err;
    if (require_dir && !pd->is_dir)
        return Q9_ERR_DIR;
    return Q9_ERR_OK;
}

static uint32_t rbf_create(Q9RBFX_PathDesc *pd, int is_dir)
{
    uint32_t parent_fd = 0U;
    const char *leaf = 0;
    uint32_t leaf_len = 0U;
    uint32_t new_fd_lsn = 0U;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = read_vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir);

    if (err != Q9_ERR_OK)
        return err;
    err = resolve_path(pd, 1, &parent_fd, &leaf, &leaf_len);
    if (err != Q9_ERR_OK)
        return err;
    if (dir_find(pd->com.dev, parent_fd, leaf, leaf_len, 0, 0, 0) == Q9_ERR_OK)
        return Q9_ERR_CEF;

    err = bitmap_alloc(pd->com.dev, pd->dd_tot, pd->dd_map, &new_fd_lsn);
    if (err != Q9_ERR_OK)
        return err;

    zero_mem(fd, sizeof(fd));
    fd[0] = is_dir ? (uint8_t)(Q9RBF_ATT_DIR | 0x3FU) : 0x3FU;
    fd[8] = 1U;                         // FD_LNK = 1
    if (is_dir) {
        uint32_t data_lsn = 0U;
        uint8_t dsec[Q9RBF_SEC_SIZE];
        err = bitmap_alloc(pd->com.dev, pd->dd_tot, pd->dd_map, &data_lsn);
        if (err != Q9_ERR_OK) {
            (void)bitmap_free(pd->com.dev, pd->dd_tot, new_fd_lsn);
            return err;
        }
        zero_mem(dsec, sizeof(dsec));
        q9_directory_record(dsec + 0U, "..", 2U, parent_fd);
        q9_directory_record(dsec + 32U, ".", 1U, new_fd_lsn);
        err = sec_write(pd->com.dev, data_lsn, dsec);
        if (err != Q9_ERR_OK)
            return err;
        put_be32(fd, 0x09U, 64U);       // 2 entries: ".." and "."
        put_be24(fd, Q9RBF_FD_SEG_OFF, data_lsn);
        put_be16(fd, Q9RBF_FD_SEG_OFF + 3U, 1U);
    }
    err = sec_write(pd->com.dev, new_fd_lsn, fd);
    if (err != Q9_ERR_OK)
        return err;
    err = dir_add(pd->com.dev, pd->dd_tot, pd->dd_map, parent_fd, leaf, leaf_len, new_fd_lsn);
    if (err != Q9_ERR_OK)
        return err;
    return load_fd_into_pd(pd, new_fd_lsn);
}

static uint32_t rbf_delete(Q9RBFX_PathDesc *pd)
{
    uint32_t parent_fd = 0U;
    const char *leaf = 0;
    uint32_t leaf_len = 0U;
    uint32_t child_fd = 0U;
    uint32_t ent_sec = 0U;
    uint32_t ent_off = 0U;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t i;
    uint32_t err = read_vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir);

    if (err != Q9_ERR_OK)
        return err;
    err = resolve_path(pd, 1, &parent_fd, &leaf, &leaf_len);
    if (err != Q9_ERR_OK)
        return err;
    err = dir_find(pd->com.dev, parent_fd, leaf, leaf_len, &child_fd, &ent_sec, &ent_off);
    if (err != Q9_ERR_OK)
        return err;

    err = sec_read(pd->com.dev, child_fd, fd);
    if (err != Q9_ERR_OK)
        return err;

    // Free all data segments and the FD sector itself.
    for (i = 0U; i < Q9RBF_FD_MAX_SEGS; ++i) {
        uint32_t off = Q9RBF_FD_SEG_OFF + i * Q9RBF_FD_SEG_SIZE;
        uint32_t seg_lsn = be24(fd, off);
        uint32_t seg_cnt = be16(fd, off + 3U);
        uint32_t k;
        if (seg_cnt == 0U)
            break;
        for (k = 0U; k < seg_cnt; ++k)
            (void)bitmap_free(pd->com.dev, pd->dd_tot, seg_lsn + k);
    }
    (void)bitmap_free(pd->com.dev, pd->dd_tot, child_fd);

    err = sec_read(pd->com.dev, ent_sec, sec);
    if (err != Q9_ERR_OK)
        return err;
    zero_mem(sec + ent_off, Q9RBF_DIR_ENT_SIZE);
    return sec_write(pd->com.dev, ent_sec, sec);
}

static uint32_t rbf_read(uint8_t *block, Q9RBFX_PathDesc *pd, int line_mode)
{
    uint8_t *buf = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_READ_BUFFER);
    uint32_t want = q9_getle32(block, Q9_IO_READ_COUNT);
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t got = 0U;
    uint32_t cached_lsec = 0xFFFFFFFFU;
    uint32_t err;

    if ((pd->com.mode & (MODE_READ | MODE_EXEC)) == 0U)
        return Q9_ERR_BMODE;
    if (pd->file_pos >= pd->file_size) {
        q9_putle32(block, Q9_IO_READ_COUNT, 0U);
        return Q9_ERR_EOF;
    }
    err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != Q9_ERR_OK)
        return err;
    pd->file_size = be32(fd, 0x09U);

    while (got < want && pd->file_pos < pd->file_size) {
        uint32_t lsec = pd->file_pos / Q9RBF_SEC_SIZE;
        uint32_t off = pd->file_pos % Q9RBF_SEC_SIZE;
        uint8_t ch;

        if (lsec != cached_lsec) {
            uint32_t plsn = 0U;
            err = fd_map_sector(fd, lsec, &plsn);
            if (err != Q9_ERR_OK)
                break;
            err = sec_read(pd->com.dev, plsn, sec);
            if (err != Q9_ERR_OK)
                return err;
            cached_lsec = lsec;
        }
        ch = sec[off];
        buf[got++] = ch;
        ++pd->file_pos;
        if (line_mode && (ch == '\r' || ch == '\n'))
            break;
    }
    q9_putle32(block, Q9_IO_READ_COUNT, got);
    return (got == 0U && want > 0U) ? Q9_ERR_EOF : Q9_ERR_OK;
}

static uint32_t rbf_write(uint8_t *block, Q9RBFX_PathDesc *pd, int line_mode)
{
    const uint8_t *buf = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_WRITE_BUFFER);
    uint32_t want = q9_getle32(block, Q9_IO_WRITE_COUNT);
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t sent = 0U;
    uint32_t err;

    if ((pd->com.mode & MODE_WRITE) == 0U || pd->is_dir)
        return Q9_ERR_BMODE;
    err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != Q9_ERR_OK)
        return err;
    pd->file_size = be32(fd, 0x09U);

    while (sent < want) {
        uint32_t lsec = pd->file_pos / Q9RBF_SEC_SIZE;
        uint32_t off = pd->file_pos % Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        int stop = 0;

        while (fd_map_sector(fd, lsec, &plsn) != Q9_ERR_OK) {
            err = fd_append_sector(pd->com.dev, pd->dd_tot, pd->dd_map, pd->fd_lsn, fd, &plsn);
            if (err != Q9_ERR_OK) {
                q9_putle32(block, Q9_IO_WRITE_COUNT, sent);
                return err;
            }
        }
        err = sec_read(pd->com.dev, plsn, sec);
        if (err != Q9_ERR_OK)
            return err;
        while (sent < want && off < Q9RBF_SEC_SIZE) {
            uint8_t ch = buf[sent++];
            sec[off++] = ch;
            ++pd->file_pos;
            if (line_mode && (ch == '\r' || ch == '\n')) {
                stop = 1;
                break;
            }
        }
        err = sec_write(pd->com.dev, plsn, sec);
        if (err != Q9_ERR_OK)
            return err;
        if (pd->file_pos > pd->file_size)
            pd->file_size = pd->file_pos;
        if (stop)
            break;
    }

    put_be32(fd, 0x09U, pd->file_size);
    err = sec_write(pd->com.dev, pd->fd_lsn, fd);
    q9_putle32(block, Q9_IO_WRITE_COUNT, sent);
    return err;
}

static uint32_t rbf_seek(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    pd->file_pos = q9_getle32(block, Q9_IO_SEEK_OFFSET);
    return Q9_ERR_OK;
}

static uint32_t rbf_getstat(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_GETSTAT_CODE);
    uint8_t *param = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM);
    uint32_t i;

    if (code == SS_OPT) {
        if (param == 0)
            return Q9_ERR_PARAM;
        zero_mem(param, 32U);
        param[0] = (uint8_t)Q9_DT_RBF;
        return Q9_ERR_OK;
    }
    if (code == SS_FD || code == SS_FDINF) {
        uint8_t fd[Q9RBF_SEC_SIZE];
        uint32_t lsn, err;
        if (param == 0) return Q9_ERR_PARAM;
        lsn = code == SS_FD ? pd->fd_lsn : q9_getle32(param, 0U);
        if (lsn == 0U || lsn >= pd->dd_tot) return Q9_ERR_PARAM;
        err = sec_read(pd->com.dev, lsn, fd);
        if (err != Q9_ERR_OK) return err;
        for (i = 0U; i < 256U; ++i) param[i + (code == SS_FDINF ? 4U : 0U)] = fd[i];
        return Q9_ERR_OK;
    }
    if (code == SS_SIZE) {
        if (param == 0)
            return Q9_ERR_PARAM;
        q9_putle32(param, 0U, pd->file_size);
        return Q9_ERR_OK;
    }
    if (code == SS_POS) {
        if (param == 0)
            return Q9_ERR_PARAM;
        q9_putle32(param, 0U, pd->file_pos);
        return Q9_ERR_OK;
    }
    if (code == SS_EOF)
        return (pd->file_pos >= pd->file_size) ? Q9_ERR_EOF : Q9_ERR_OK;
    if (code == SS_DEVNM) {
        const char *name;
        if (param == 0 || pd->com.dev == 0 || pd->com.dev->desc_module == 0)
            return Q9_ERR_PARAM;
        name = (const char *)pd->com.dev->desc_module + pd->com.dev->desc_module->name;
        for (i = 0U; i < 31U && name[i] != '\0'; ++i)
            param[i] = (uint8_t)name[i];
        param[i] = 0U;
        return Q9_ERR_OK;
    }
    return Q9_ERR_UNKSVC;
}

static uint32_t rbf_setstat(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_SETSTAT_CODE);
    const uint8_t *param = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_SETSTAT_PARAM);

    if (code == SS_RENAME) {
        uint32_t lengths[2], which, i, child, sector, offset, other, error;
        uint8_t data[Q9RBF_SEC_SIZE];
        if (param == 0 || !pd->is_dir || !(pd->com.mode & MODE_WRITE))
            return Q9_ERR_BMODE;
        for (which = 0U; which < 2U; ++which) {
            const uint8_t *name = param + which * 64U;
            for (i = 0U; i <= Q9RBF_DIR_NAME_MAX && name[i] != 0U; ++i)
                if (name[i] < 33U || name[i] >= 127U || name[i] == '/') return Q9_ERR_BPNAM;
            if (i == 0U || i > Q9RBF_DIR_NAME_MAX ||
                (name[0] == '.' && (i == 1U || (i == 2U && name[1] == '.')))) return Q9_ERR_BPNAM;
            lengths[which] = i;
        }
        error = dir_find(pd->com.dev, pd->fd_lsn, (const char *)param, lengths[0], &child, &sector, &offset);
        if (error != Q9_ERR_OK) return error;
        error = dir_find(pd->com.dev, pd->fd_lsn, (const char *)param + 64U, lengths[1], &other, 0, 0);
        if (error == Q9_ERR_OK && other != child) return Q9_ERR_CEF;
        if (error != Q9_ERR_OK && error != Q9_ERR_PNNF) return error;
        error = sec_read(pd->com.dev, sector, data);
        if (error != Q9_ERR_OK) return error;
        q9_directory_record(data + offset, (const char *)param + 64U, lengths[1], child);
        return sec_write(pd->com.dev, sector, data);
    }
    if (code == SS_SIZE) {
        uint8_t fd[Q9RBF_SEC_SIZE];
        uint32_t new_sz;
        uint32_t err;
        if (param == 0 || pd->is_dir)
            return Q9_ERR_PARAM;
        new_sz = q9_getle32(param, 0U);
        err = sec_read(pd->com.dev, pd->fd_lsn, fd);
        if (err != Q9_ERR_OK)
            return err;
        pd->file_size = new_sz;
        put_be32(fd, 0x09U, new_sz);
        return sec_write(pd->com.dev, pd->fd_lsn, fd);
    }
    return Q9_ERR_UNKSVC;
}

uint32_t q9rbfx_dispatch(Q9RBFX_State *st, uint32_t index, uint8_t *block, void *arg)
{
    (void)st;
    if (index == Q9_FM_ATTACH)
        return rbf_attach((Q9_DevList *)arg);
    if (index == Q9_FM_DETACH)
        return rbf_detach((Q9_DevList *)arg);
    Q9RBFX_PathDesc *pd = arg;
    Q9_RbfDrvDispatch *drv = pd ? drv_dispatch(pd->com.dev) : 0;
    if (drv && drv->magic == Q9_RAWDRV_MAGIC) {
        if (index == Q9_FM_CLOSE || index == Q9_FM_DUP) return Q9_ERR_OK;
        if (index == Q9_FM_OPEN) {
            const char *name = (const char *)pd->com.name;
            if (pd->com.mode != MODE_READ) return Q9_ERR_BMODE;
            if (!name || *name++ != '/') return Q9_ERR_BPNAM;
            while (*name && *name != '/' && *name != '@') ++name;
            return !*name || (*name == '@' && !name[1]) ? Q9_ERR_OK : Q9_ERR_BPNAM;
        }
        if (index == Q9_FM_GETSTAT) {
            void *param = (void *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM);
            if (!param) return Q9_ERR_PARAM;
            return ((Q9_RawDispatch *)drv)->status((void *)(uintptr_t)pd->com.dev->drv_globals,
                                                   q9_getle16(block, Q9_IO_GETSTAT_CODE), param);
        }
        return Q9_ERR_BMODE;
    }
    if (index == Q9_FM_OPEN)
        return rbf_open((Q9RBFX_PathDesc *)arg, 0);
    if (index == Q9_FM_CHGDIR)
        return rbf_open((Q9RBFX_PathDesc *)arg, 1);
    if (index == Q9_FM_CREATE)
        return rbf_create((Q9RBFX_PathDesc *)arg, 0);
    if (index == Q9_FM_MAKDIR)
        return rbf_create((Q9RBFX_PathDesc *)arg, 1);
    if (index == Q9_FM_DELETE)
        return rbf_delete((Q9RBFX_PathDesc *)arg);
    if (index == Q9_FM_CLOSE || index == Q9_FM_DUP)
        return Q9_ERR_OK;
    if (index == Q9_FM_READ)
        return rbf_read(block, (Q9RBFX_PathDesc *)arg, 0);
    if (index == Q9_FM_READLN)
        return rbf_read(block, (Q9RBFX_PathDesc *)arg, 1);
    if (index == Q9_FM_WRITE)
        return rbf_write(block, (Q9RBFX_PathDesc *)arg, 0);
    if (index == Q9_FM_WRITLN)
        return rbf_write(block, (Q9RBFX_PathDesc *)arg, 1);
    if (index == Q9_FM_SEEK)
        return rbf_seek(block, (Q9RBFX_PathDesc *)arg);
    if (index == Q9_FM_GETSTAT)
        return rbf_getstat(block, (Q9RBFX_PathDesc *)arg);
    if (index == Q9_FM_SETSTAT)
        return rbf_setstat(block, (Q9RBFX_PathDesc *)arg);
    return Q9_ERR_UNKSVC;
}

#pragma GCC visibility pop
