//-------------------------------------------------------------------------------------------------
// File:         q9rbf.c
//
// Description:  shared 32-bit Random Block File Manager (module "rbf" in the file rbf32; the 68k
//               manager has the same module name):
//               implements the standard Q9 RBF on-disk format (LSN 0 identification sector,
//               allocation bitmap at LSN 1..N with one bit per cluster of DD_BIT sectors, 512-byte
//               file descriptors with 5-byte BE segment lists, 32-byte directory entries with
//               bit-7 terminated names). Supports Attach, Detach, Open, Create,
//               ChgDir, MakDir, Delete, Close, Dup, Read, ReadLn, Write, WritLn, Seek,
//               GetStat (SS_Opt, SS_Size, SS_Pos, SS_EOF, SS_DevNm) and SetStat (SS_Size).
//               OS-9000 RBF in either byte order (512-byte blocks) is detected from the identification
//               block: read, create, write, delete, SetStat SS_Size and SS_Rename, with owner and
//               time stamps (q9rbf_os9000_write.h).
//               Position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.15
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
// 26-12-12| 0.11| OS-9000 RBF: detection, read, write, SetStat, owner and time stamps       | cla
// 26-12-13| 0.12| Classic RBF: clusters (DD_BIT) for volumes beyond 256 MiB                | cla
// 26-12-13| 0.13| Module name rbf32                                                        | cla
// 26-12-13| 0.14| Module name rbf again, file name rbf32                                   | cla
// 26-12-13| 0.15| Shared layout: classic disk code in volume.h, raw drivers, Q9 error codes  | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "../../../include/q9errno.h"
#include "q9rbf.h"
#include "q9endian.h"
#include "q9iosvc_32.h"
#include "q9k_svcnum.h"
#include "../common/rbf_format.h"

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

#define Q9RBF_OS9K_SYNC     0xadb0b0adU // first long of an OS-9000 identification block
#define Q9RBF_OS9K_NAME_MAX 43U     // longest OS-9000 file name
#define Q9RBF_RID_FLAGS     24U     // u16 rid_flags of the OS-9000 identification block
#define Q9RBF_RID_EPOCH70   1U      // RID_FLAG_EPOCH: time stamps count from 1970, else 1980

// Path-local disk format. Zero remains classic. Keep the epoch independent of byte order.
#define OS9K_TIME70 1U
#define OS9K_TIME80 2U
#define OS9K_BIG    4U

static inline q9_rbf_format os9k_format(const Q9RBFX_PathDesc *pd)
{
    return (pd->disk_format & OS9K_BIG) ? Q9_RBF_OS9000_BE : Q9_RBF_OS9000_LE;
}

static uint32_t vol_info(Q9_DevList *dev, uint32_t *dd_tot, uint32_t *dd_map,
                         uint32_t *dd_dir, uint8_t *disk_format, uint32_t *dd_cluster)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(dev, 0U, sec);

    if (err != Q9_ERR_OK)
        return err;
    *disk_format = 0U;
    *dd_cluster = 1U;
    if (q9_getle32(sec, 0U) == Q9RBF_OS9K_SYNC) {
        q9_rbf_volume volume;
        if (q9_rbf_decode_volume(sec, sizeof(sec), 0U, &volume) != 0 ||
            !q9_rbf_os9000(volume.format) || volume.block_size != Q9RBF_SEC_SIZE)
            return Q9_ERR_PARAM;
        *dd_tot = volume.blocks;
        *dd_dir = volume.root_fd;
        *dd_map = volume.bitmap_fd;
        *disk_format = (q9_rbf_u16(volume.format, sec + Q9RBF_RID_FLAGS) & Q9RBF_RID_EPOCH70)
                     ? OS9K_TIME70 : OS9K_TIME80;
        if (volume.format == Q9_RBF_OS9000_BE) *disk_format |= OS9K_BIG;
        return Q9_ERR_OK;
    }
    return parse_vol_info(sec, dd_tot, dd_map, dd_dir, dd_cluster);
}

static q9_rbf_volume os9k_volume(const Q9RBFX_PathDesc *pd)
{
    q9_rbf_volume v;
    v.format = os9k_format(pd);
    v.blocks = pd->dd_tot;
    v.root_fd = pd->dd_dir;
    v.bitmap_fd = pd->dd_map;
    v.block_size = Q9RBF_SEC_SIZE;
    return v;
}

#define OS9K_SEGMENTS       ((Q9RBF_SEC_SIZE - 56U) / 8U)   /* segment slots per FD block */
#define OS9K_LINK_PREV      (Q9RBF_SEC_SIZE - 8U)           /* u32 link_prev */
#define OS9K_LINK_NEXT      (Q9RBF_SEC_SIZE - 4U)           /* u32 link_next */

/* Follow one link, validating the new block before using any segment from it.
 * The caller supplies the existing sector buffer to keep stack use bounded. */
static uint32_t os9k_next_fd(Q9RBFX_PathDesc *pd, uint32_t root, uint32_t *current,
                              uint8_t *fd)
{
    q9_rbf_volume volume = os9k_volume(pd);
    uint32_t next = q9_rbf_u32(volume.format, fd + OS9K_LINK_NEXT);
    uint32_t err;
    if (next == root) return Q9_ERR_EOF;
    if (!next || next >= volume.blocks || next == *current) return Q9_ERR_PARAM;
    err = sec_read(pd->com.dev, next, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_check_descriptor(&volume, fd, Q9RBF_SEC_SIZE) ||
        q9_rbf_u32(volume.format, fd + OS9K_LINK_PREV) != *current) return Q9_ERR_PARAM;
    *current = next;
    return Q9_ERR_OK;
}

/* OS-9000 stores either inline bytes or a possibly chained segment list. */
static uint32_t os9k_read_at(Q9RBFX_PathDesc *pd, uint32_t fd_lsn, uint32_t pos,
                             uint8_t *dst, uint32_t count, uint32_t *actual)
{
    uint8_t fd[Q9RBF_SEC_SIZE], data[Q9RBF_SEC_SIZE];
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint32_t current = fd_lsn, err, chain = 0U, logical = 0U, done = 0U;
    uint32_t i;
    *actual = 0U;
    if (!current || current >= volume.blocks) return Q9_ERR_PARAM;
    err = sec_read(pd->com.dev, current, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) != 0) return Q9_ERR_PARAM;
    if (pos >= info.size || count == 0U) return Q9_ERR_OK;
    if (count > info.size - pos) count = info.size - pos;
    if (info.inline_data) {
        for (i = 0U; i < count; ++i) dst[i] = fd[48U + pos + i];
        *actual = count;
        return Q9_ERR_OK;
    }
    for (;;) {
        for (i = 0U; i < OS9K_SEGMENTS; ++i) {
            uint32_t first, blocks, k;
            if (q9_rbf_decode_segment(&volume, fd, sizeof(fd), i, &first, &blocks) != 0)
                return Q9_ERR_PARAM;
            if (!blocks) break;
            for (k = 0U; k < blocks && done < count; ++k) {
                uint32_t byte_pos, offset, n, j;
                if (logical < pos / Q9RBF_SEC_SIZE) { ++logical; continue; }
                byte_pos = pos + done;
                offset = byte_pos % Q9RBF_SEC_SIZE;
                err = sec_read(pd->com.dev, first + k, data);
                if (err != Q9_ERR_OK) return err;
                n = Q9RBF_SEC_SIZE - offset;
                if (n > count - done) n = count - done;
                for (j = 0U; j < n; ++j) dst[done + j] = data[offset + j];
                done += n;
                ++logical;
            }
            if (done == count) { *actual = done; return Q9_ERR_OK; }
        }
        if (++chain > volume.blocks) return Q9_ERR_PARAM;
        err = os9k_next_fd(pd, fd_lsn, &current, fd);
        if (err == Q9_ERR_EOF) break;
        if (err != Q9_ERR_OK) return err;
    }
    return Q9_ERR_PARAM;
}

static uint32_t os9k_dir_find(Q9RBFX_PathDesc *pd, uint32_t fd_lsn,
                              const char *name, uint32_t len, uint32_t *out_fd)
{
    uint8_t fd[Q9RBF_SEC_SIZE], entry[64];
    char decoded[45];
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint32_t pos, actual, child, err, i;
    err = sec_read(pd->com.dev, fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || !info.directory || info.size % 64U)
        return Q9_ERR_PARAM;
    for (pos = 0U; pos < info.size; pos += 64U) {
        err = os9k_read_at(pd, fd_lsn, pos, entry, sizeof(entry), &actual);
        if (err != Q9_ERR_OK || actual != sizeof(entry)) return err != Q9_ERR_OK ? err : Q9_ERR_PARAM;
        if (q9_rbf_decode_dirent(&volume, entry, sizeof(entry), decoded, sizeof(decoded), &child))
            return Q9_ERR_PARAM;
        if (!decoded[0]) continue;
        for (i = 0U; i < len && decoded[i] && to_lower(decoded[i]) == to_lower(name[i]); ++i) {}
        if (i == len && decoded[i] == 0) { *out_fd = child; return Q9_ERR_OK; }
    }
    return Q9_ERR_PNNF;
}

// Walks the components of p from the directory cur_fd on an OS-9000 volume (as rbf_walk).
static uint32_t os9k_walk(Q9RBFX_PathDesc *pd, uint32_t cur_fd, const char *p, int want_parent,
                          uint32_t *out_fd, const char **leaf, uint32_t *leaf_len)
{
    if (*p == '\0') {
        if (want_parent)
            return Q9_ERR_BPNAM;
        *out_fd = cur_fd;
        return Q9_ERR_OK;
    }
    for (;;) {
        const char *seg = p;
        uint32_t slen = 0U;
        uint32_t next_fd = 0U;
        uint32_t err;

        while (*p != '\0' && *p != '/') {
            ++p;
            ++slen;
        }
        while (*p == '/')
            ++p;
        if (slen > Q9RBF_OS9K_NAME_MAX)
            return Q9_ERR_BPNAM;
        if (slen == 0U)
            break;
        if (*p == '\0' && want_parent) {
            *out_fd = cur_fd;
            *leaf = seg;
            *leaf_len = slen;
            return Q9_ERR_OK;
        }
        err = os9k_dir_find(pd, cur_fd, seg, slen, &next_fd);
        if (err != Q9_ERR_OK)
            return err;
        cur_fd = next_fd;
        if (*p == '\0')
            break;
    }
    *out_fd = cur_fd;
    return Q9_ERR_OK;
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

    if (pd->disk_format)
        return os9k_walk(pd, cur_fd, p, want_parent, out_fd, leaf, leaf_len);
    return rbf_walk(pd->com.dev, cur_fd, p, want_parent, out_fd, leaf, leaf_len);
}

static uint32_t load_fd_into_pd(Q9RBFX_PathDesc *pd, uint32_t fd_lsn)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(pd->com.dev, fd_lsn, fd);

    if (err != Q9_ERR_OK)
        return err;
    pd->fd_lsn = fd_lsn;
    if (pd->disk_format) {
        q9_rbf_volume volume = os9k_volume(pd);
        q9_rbf_fd info;
        if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info)) return Q9_ERR_PARAM;
        pd->fd_att = info.directory ? Q9RBF_ATT_DIR : 0U;
        pd->is_dir = (uint8_t)info.directory;
        pd->file_size = info.size;
        pd->file_pos = 0U;
        return Q9_ERR_OK;
    }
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
    uint32_t err = vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir, &pd->disk_format,
                            &pd->dd_cluster);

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

#include "q9rbf_os9000_write.h"

static uint32_t rbf_create(Q9RBFX_PathDesc *pd, int is_dir)
{
    uint32_t parent_fd = 0U;
    const char *leaf = 0;
    uint32_t leaf_len = 0U;
    uint32_t new_fd_lsn = 0U;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir, &pd->disk_format,
                            &pd->dd_cluster);

    if (err != Q9_ERR_OK)
        return err;
    err = resolve_path(pd, 1, &parent_fd, &leaf, &leaf_len);
    if (err != Q9_ERR_OK)
        return err;
    if (pd->disk_format) {
        err = os9k_create(pd, parent_fd, leaf, leaf_len, is_dir, &new_fd_lsn);
        return err != Q9_ERR_OK ? err : load_fd_into_pd(pd, new_fd_lsn);
    }
    if (dir_find(pd->com.dev, parent_fd, leaf, leaf_len, 0, 0, 0) == Q9_ERR_OK)
        return Q9_ERR_CEF;

    err = bitmap_alloc(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, &new_fd_lsn);
    if (err != Q9_ERR_OK)
        return err;

    zero_mem(fd, sizeof(fd));
    fd[0] = is_dir ? (uint8_t)(Q9RBF_ATT_DIR | 0x3FU) : 0x3FU;
    fd[8] = 1U;                         // FD_LNK = 1
    if (is_dir) {
        uint32_t data_lsn = 0U;
        uint8_t dsec[Q9RBF_SEC_SIZE];
        err = bitmap_alloc(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, &data_lsn);
        if (err != Q9_ERR_OK) {
            (void)bitmap_free(pd->com.dev, pd->dd_tot, pd->dd_cluster, new_fd_lsn);
            return err;
        }
        zero_mem(dsec, sizeof(dsec));
        q9_directory_record(dsec + 0U, "..", 2U, parent_fd);
        q9_directory_record(dsec + Q9RBF_DIR_ENT_SIZE, ".", 1U, new_fd_lsn);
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
    err = dir_add(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, parent_fd, leaf, leaf_len,
                  new_fd_lsn);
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
    uint32_t err = vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir, &pd->disk_format,
                            &pd->dd_cluster);

    if (err != Q9_ERR_OK)
        return err;
    err = resolve_path(pd, 1, &parent_fd, &leaf, &leaf_len);
    if (err != Q9_ERR_OK)
        return err;
    if (pd->disk_format)
        return os9k_delete(pd, parent_fd, leaf, leaf_len);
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
        if (seg_cnt == 0U)
            break;
        bitmap_free_range(pd->com.dev, pd->dd_tot, pd->dd_cluster, seg_lsn, seg_cnt);
    }
    (void)bitmap_free(pd->com.dev, pd->dd_tot, pd->dd_cluster, child_fd);

    err = sec_read(pd->com.dev, ent_sec, sec);
    if (err != Q9_ERR_OK)
        return err;
    zero_mem(sec + ent_off, Q9RBF_DIR_ENT_SIZE);
    return sec_write(pd->com.dev, ent_sec, sec);
}

// Reads up to want bytes at the file position into buf (ReadLn: up to the first line end).
// got receives the number of bytes read. Shared by the parameter-block and the native entry.
static uint32_t rbf_read_buf(Q9RBFX_PathDesc *pd, uint8_t *buf, uint32_t want, int line_mode,
                             uint32_t *out_got)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t got = 0U;
    uint32_t cached_lsec = 0xFFFFFFFFU;
    uint32_t err;

    if ((pd->com.mode & (MODE_READ | MODE_EXEC)) == 0U)
        return Q9_ERR_BMODE;
    *out_got = 0U;
    if (pd->file_pos >= pd->file_size)
        return Q9_ERR_EOF;
    if (pd->disk_format) {
        uint32_t i;
        err = os9k_read_at(pd, pd->fd_lsn, pd->file_pos, buf, want, &got);
        if (err != Q9_ERR_OK) return err;
        if (line_mode) {
            for (i = 0U; i < got; ++i) {
                if (buf[i] == '\r' || buf[i] == '\n') { got = i + 1U; break; }
            }
        }
        pd->file_pos += got;
        *out_got = got;
        return (got == 0U && want > 0U) ? Q9_ERR_EOF : Q9_ERR_OK;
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
            if (err != Q9_ERR_OK) {
                *out_got = got;
                return err;
            }
            cached_lsec = lsec;
        }
        ch = sec[off];
        buf[got++] = ch;
        ++pd->file_pos;
        if (line_mode && (ch == '\r' || ch == '\n'))
            break;
    }
    *out_got = got;
    return (got == 0U && want > 0U) ? Q9_ERR_EOF : Q9_ERR_OK;
}

static uint32_t rbf_read(uint8_t *block, Q9RBFX_PathDesc *pd, int line_mode)
{
    uint8_t *buf = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_READ_BUFFER);
    uint32_t got = 0U;
    uint32_t err = rbf_read_buf(pd, buf, q9_getle32(block, Q9_IO_READ_COUNT), line_mode, &got);

    q9_putle32(block, Q9_IO_READ_COUNT, got);
    return err;
}

// Writes want bytes of buf at the file position of a classic file (WritLn: up to the first line
// end), growing it sector by sector. sent receives the number of bytes written, also on errors.
static uint32_t classic_write(Q9RBFX_PathDesc *pd, const uint8_t *buf, uint32_t want, int line_mode,
                              uint32_t *out_sent)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t sent = 0U;
    uint32_t err;

    err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != Q9_ERR_OK) {
        *out_sent = sent;
        return err;
    }
    pd->file_size = be32(fd, 0x09U);

    while (sent < want) {
        uint32_t lsec = pd->file_pos / Q9RBF_SEC_SIZE;
        uint32_t off = pd->file_pos % Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        int stop = 0;

        while (fd_map_sector(fd, lsec, &plsn) != Q9_ERR_OK) {
            err = fd_append_sector(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, pd->fd_lsn,
                                   fd, &plsn);
            if (err != Q9_ERR_OK) {
                *out_sent = sent;
                return err;
            }
        }
        err = sec_read(pd->com.dev, plsn, sec);
        if (err != Q9_ERR_OK) {
            *out_sent = sent;
            return err;
        }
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
        if (err != Q9_ERR_OK) {
            *out_sent = sent;
            return err;
        }
        if (pd->file_pos > pd->file_size)
            pd->file_size = pd->file_pos;
        if (stop)
            break;
    }

    put_be32(fd, 0x09U, pd->file_size);
    *out_sent = sent;
    return sec_write(pd->com.dev, pd->fd_lsn, fd);
}

// Writes want bytes of buf at the file position (WritLn: up to the first line end). sent
// receives the number of bytes written, also on errors.
static uint32_t rbf_write_buf(Q9RBFX_PathDesc *pd, const uint8_t *buf, uint32_t want, int line_mode,
                              uint32_t *out_sent)
{
    uint32_t err;

    *out_sent = 0U;
    if ((pd->com.mode & MODE_WRITE) == 0U || pd->is_dir)
        return Q9_ERR_BMODE;
    if (pd->disk_format) {
        uint32_t n = want, done = 0U, i;
        if (line_mode) {
            for (i = 0U; i < want; ++i) {
                if (buf[i] == '\r' || buf[i] == '\n') { n = i + 1U; break; }
            }
        }
        err = os9k_write_at(pd, pd->fd_lsn, pd->file_pos, buf, n, &done);
        pd->file_pos += done;
        if (pd->file_pos > pd->file_size)
            pd->file_size = pd->file_pos;
        *out_sent = done;
        if (err == Q9_ERR_OK && done)
            err = os9k_touch(pd, pd->fd_lsn);
        return err;
    }
    return classic_write(pd, buf, want, line_mode, out_sent);
}

static uint32_t rbf_write(uint8_t *block, Q9RBFX_PathDesc *pd, int line_mode)
{
    const uint8_t *buf = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_WRITE_BUFFER);
    uint32_t sent = 0U;
    uint32_t err = rbf_write_buf(pd, buf, q9_getle32(block, Q9_IO_WRITE_COUNT), line_mode, &sent);

    q9_putle32(block, Q9_IO_WRITE_COUNT, sent);
    return err;
}

static uint32_t rbf_seek(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    pd->file_pos = q9_getle32(block, Q9_IO_SEEK_OFFSET);
    return Q9_ERR_OK;
}

#include "../../../include/q9io_abi.h"

static uint32_t rbf_space(Q9RBFX_PathDesc *pd, uint8_t *out)
{
    uint8_t bitmap[Q9RBF_SEC_SIZE];
    uint32_t cluster = pd->disk_format ? 1 : pd->dd_cluster;
    if (!out || !cluster) return Q9_ERR_PARAM;
    uint32_t units = pd->dd_tot / cluster, available = 0;
    for (uint32_t unit = 0; unit < units; ++unit) {
        unsigned bit = unit % (sizeof bitmap * 8);
        if (!bit) {
            uint32_t index = unit / (sizeof bitmap * 8), lsn = 1 + index;
            if (pd->disk_format) {
                uint32_t err = os9k_bitmap_block(pd, index, &lsn);
                if (err) return err;
            }
            uint32_t err = sec_read(pd->com.dev, lsn, bitmap);
            if (err) return err;
        }
        if (!(bitmap[bit / 8] & (0x80U >> (bit % 8)))) ++available;
    }
    q9_putle32(out, 0, units);
    q9_putle32(out, 4, available);
    q9_putle32(out, 8, cluster * Q9RBF_SEC_SIZE);
    return 0;
}

static uint32_t rbf_getstat_param(Q9RBFX_PathDesc *pd, uint16_t code, uint8_t *param)
{
    uint32_t i;

    if (code == Q9A_SS_SPACE) return rbf_space(pd, param);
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

static uint32_t rbf_getstat(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    return rbf_getstat_param(pd, q9_getle16(block, Q9_IO_GETSTAT_CODE),
                             (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM));
}

static uint32_t rbf_setstat_param(Q9RBFX_PathDesc *pd, uint16_t code, const uint8_t *param)
{
    if (pd->disk_format) return os9k_setstat(pd, code, param);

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

static uint32_t rbf_setstat(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    return rbf_setstat_param(pd, q9_getle16(block, Q9_IO_SETSTAT_CODE),
                             (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_SETSTAT_PARAM));
}

#ifndef Q9RBF_NO_DISPATCH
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
#endif

#pragma GCC visibility pop
