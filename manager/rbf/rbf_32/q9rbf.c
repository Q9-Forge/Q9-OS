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
//               OS-9000 little-endian RBF (512-byte blocks) is detected from the identification
//               block: read, create, write, delete, SetStat SS_Size and SS_Rename, with owner and
//               time stamps (q9rbf_os9000_write.h).
//               Position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.14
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
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rbf.h"
#include "q9endian.h"
#include "q9iosvc_x86.h"
#include "q9k_svcnum.h"
#include "../common/rbf_format.h"

#define ERR_OK          0U
#define ERR_BMODE       0xCBU
#define ERR_UNKSVC      0xD0U
#define ERR_EOF         0xD3U
#define ERR_BPNAM       0xD7U
#define ERR_PNNF        0xD8U
#define ERR_FULL        0xF8U
#define ERR_CEF         0xDAU
#define ERR_PARAM       0xE1U
#define ERR_DIR         0xD6U       // bad mode / directory error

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

static uint16_t be16(const uint8_t *p, uint32_t off)
{
    return (uint16_t)(((uint16_t)p[off] << 8) | p[off + 1U]);
}

static uint32_t be24(const uint8_t *p, uint32_t off)
{
    return ((uint32_t)p[off] << 16) | ((uint32_t)p[off + 1U] << 8) | p[off + 2U];
}

static uint32_t be32(const uint8_t *p, uint32_t off)
{
    return ((uint32_t)be16(p, off) << 16) | be16(p, off + 2U);
}

static void put_be16(uint8_t *p, uint32_t off, uint16_t v)
{
    p[off + 0U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 1U] = (uint8_t)(v & 0xFFU);
}

static void put_be24(uint8_t *p, uint32_t off, uint32_t v)
{
    p[off + 0U] = (uint8_t)((v >> 16) & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 2U] = (uint8_t)(v & 0xFFU);
}

static void put_be32(uint8_t *p, uint32_t off, uint32_t v)
{
    put_be16(p, off, (uint16_t)(v >> 16));
    put_be16(p, off + 2U, (uint16_t)(v & 0xFFFFU));
}

static void zero_mem(void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t i;

    for (i = 0U; i < n; ++i)
        p[i] = 0U;
}

static Q9_RbfDrvDispatch *drv_dispatch(Q9_DevList *dev)
{
    Q9_RbfDrvDispatch *d;

    if (dev == 0 || dev->drv_static == 0)
        return 0;
    d = (Q9_RbfDrvDispatch *)dev->drv_static;
    if (d->magic != Q9_RBFDRV_MAGIC)
        return 0;
    return d;
}

static uint32_t sec_read(Q9_DevList *dev, uint32_t lba, uint8_t *buf)
{
    Q9_RbfDrvDispatch *d = drv_dispatch(dev);

    if (d == 0 || d->read_sec == 0)
        return ERR_UNKSVC;
    return d->read_sec((void *)(uintptr_t)dev->drv_globals, dev, lba, buf);
}

static uint32_t sec_write(Q9_DevList *dev, uint32_t lba, const uint8_t *buf)
{
    Q9_RbfDrvDispatch *d = drv_dispatch(dev);

    if (d == 0 || d->write_sec == 0)
        return ERR_UNKSVC;
    return d->write_sec((void *)(uintptr_t)dev->drv_globals, dev, lba, buf);
}

#define Q9RBF_DD_BIT        0x06U   // u16 BE sectors per cluster of the classic bitmap, 0 = 1
#define Q9RBF_RID_FLAGS     24U     // u16 rid_flags of the OS-9000 identification block
#define Q9RBF_RID_EPOCH70   1U      // RID_FLAG_EPOCH: time stamps count from 1970, else 1980

static uint32_t read_vol_info(Q9_DevList *dev, uint32_t *dd_tot, uint32_t *dd_map,
                              uint32_t *dd_dir, uint8_t *disk_format, uint32_t *dd_cluster)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(dev, 0U, sec);

    if (err != ERR_OK)
        return err;
    *disk_format = 0U;
    *dd_cluster = 1U;
    if (q9_getle32(sec, 0U) == 0xadb0b0adU) {
        q9_rbf_volume volume;
        if (q9_rbf_decode_volume(sec, sizeof(sec), 0U, &volume) != 0 ||
            volume.format != Q9_RBF_OS9000_LE || volume.block_size != Q9RBF_SEC_SIZE)
            return ERR_PARAM;
        *dd_tot = volume.blocks;
        *dd_dir = volume.root_fd;
        *dd_map = volume.bitmap_fd;
        *disk_format = (q9_getle16(sec, Q9RBF_RID_FLAGS) & Q9RBF_RID_EPOCH70) ? 1U : 2U;
        return ERR_OK;
    }
    *dd_tot = be24(sec, 0x00U);
    *dd_map = be16(sec, 0x04U);
    *dd_dir = be24(sec, 0x08U);
    *dd_cluster = be16(sec, Q9RBF_DD_BIT) ? be16(sec, Q9RBF_DD_BIT) : 1U;
    if (*dd_tot < 4U || *dd_dir == 0U || *dd_dir >= *dd_tot)
        return ERR_PNNF;
    return ERR_OK;
}

static q9_rbf_volume os9k_volume(const Q9RBFX_PathDesc *pd)
{
    q9_rbf_volume v;
    v.format = Q9_RBF_OS9000_LE;
    v.blocks = pd->dd_tot;
    v.root_fd = pd->dd_dir;
    v.bitmap_fd = pd->dd_map;
    v.block_size = Q9RBF_SEC_SIZE;
    return v;
}

// Allocate one free sector from the volume allocation bitmap (LSN 1..).
// Classic bitmap: one bit per cluster of dd_cluster sectors, from LSN 1 on. Allocates the first
// free cluster that lies completely inside the volume; out_lsn is its first sector.
static uint32_t bitmap_alloc(Q9_DevList *dev, uint32_t dd_tot, uint32_t dd_map,
                             uint32_t dd_cluster, uint32_t *out_lsn)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t map_secs = (dd_map + Q9RBF_SEC_SIZE - 1U) / Q9RBF_SEC_SIZE;
    uint32_t clusters = dd_tot / dd_cluster;       // a partial last cluster is not used
    uint32_t ms;

    for (ms = 0U; ms < map_secs; ++ms) {
        uint32_t err = sec_read(dev, 1U + ms, sec);
        uint32_t b;
        if (err != ERR_OK)
            return err;
        for (b = 0U; b < Q9RBF_SEC_SIZE; ++b) {
            uint32_t bit;
            if (ms * Q9RBF_SEC_SIZE + b >= dd_map)
                break;
            if (sec[b] == 0xFFU)
                continue;
            for (bit = 0U; bit < 8U; ++bit) {
                uint8_t mask = (uint8_t)(0x80U >> bit);
                uint32_t cluster = (ms * Q9RBF_SEC_SIZE + b) * 8U + bit;
                if (cluster >= clusters)
                    return ERR_FULL;
                if ((sec[b] & mask) == 0U) {
                    sec[b] |= mask;
                    err = sec_write(dev, 1U + ms, sec);
                    if (err != ERR_OK)
                        return err;
                    *out_lsn = cluster * dd_cluster;
                    return ERR_OK;
                }
            }
        }
    }
    return ERR_FULL;
}

// Clears the bit of the cluster that holds lsn.
static uint32_t bitmap_free(Q9_DevList *dev, uint32_t dd_tot, uint32_t dd_cluster, uint32_t lsn)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t cluster = lsn / dd_cluster;
    uint32_t byte_idx = cluster >> 3;
    uint32_t map_sec = 1U + (byte_idx / Q9RBF_SEC_SIZE);
    uint32_t off = byte_idx % Q9RBF_SEC_SIZE;
    uint8_t mask = (uint8_t)(0x80U >> (cluster & 7U));
    uint32_t err;

    if (cluster == 0U || lsn >= dd_tot)
        return ERR_OK;
    err = sec_read(dev, map_sec, sec);
    if (err != ERR_OK)
        return err;
    sec[off] &= (uint8_t)(~mask);
    return sec_write(dev, map_sec, sec);
}

// Map logical sector index within a file descriptor to physical LSN.
static uint32_t fd_map_sector(const uint8_t *fd, uint32_t logical_sec, uint32_t *out_lsn)
{
    uint32_t i;
    uint32_t acc = 0U;

    for (i = 0U; i < Q9RBF_FD_MAX_SEGS; ++i) {
        uint32_t off = Q9RBF_FD_SEG_OFF + i * Q9RBF_FD_SEG_SIZE;
        uint32_t seg_lsn = be24(fd, off);
        uint32_t seg_cnt = be16(fd, off + 3U);
        if (seg_cnt == 0U)
            break;
        if (logical_sec < acc + seg_cnt) {
            *out_lsn = seg_lsn + (logical_sec - acc);
            return ERR_OK;
        }
        acc += seg_cnt;
    }
    return ERR_EOF;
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
    if (!current || current >= volume.blocks) return ERR_PARAM;
    err = sec_read(pd->com.dev, current, fd);
    if (err != ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) != 0) return ERR_PARAM;
    if (pos >= info.size || count == 0U) return ERR_OK;
    if (count > info.size - pos) count = info.size - pos;
    if (info.inline_data) {
        for (i = 0U; i < count; ++i) dst[i] = fd[48U + pos + i];
        *actual = count;
        return ERR_OK;
    }
    for (;;) {
        for (i = 0U; i < (Q9RBF_SEC_SIZE - 56U) / 8U; ++i) {
            uint32_t first, blocks, k;
            if (q9_rbf_decode_segment(&volume, fd, sizeof(fd), i, &first, &blocks) != 0)
                return ERR_PARAM;
            if (!blocks) break;
            for (k = 0U; k < blocks && done < count; ++k) {
                uint32_t byte_pos, offset, n, j;
                if (logical < pos / Q9RBF_SEC_SIZE) { ++logical; continue; }
                byte_pos = pos + done;
                offset = byte_pos % Q9RBF_SEC_SIZE;
                err = sec_read(pd->com.dev, first + k, data);
                if (err != ERR_OK) return err;
                n = Q9RBF_SEC_SIZE - offset;
                if (n > count - done) n = count - done;
                for (j = 0U; j < n; ++j) dst[done + j] = data[offset + j];
                done += n;
                ++logical;
            }
            if (done == count) { *actual = done; return ERR_OK; }
        }
        current = q9_getle32(fd, Q9RBF_SEC_SIZE - 4U);
        if (!current || current == fd_lsn) break;
        if (current >= volume.blocks || ++chain >= volume.blocks) return ERR_PARAM;
        err = sec_read(pd->com.dev, current, fd);
        if (err != ERR_OK) return err;
    }
    return ERR_PARAM;
}

static char to_lower(char c);

static uint32_t os9k_dir_find(Q9RBFX_PathDesc *pd, uint32_t fd_lsn,
                              const char *name, uint32_t len, uint32_t *out_fd)
{
    uint8_t fd[Q9RBF_SEC_SIZE], entry[64];
    char decoded[45];
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint32_t pos, actual, child, err, i;
    err = sec_read(pd->com.dev, fd_lsn, fd);
    if (err != ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || !info.directory || info.size % 64U)
        return ERR_PARAM;
    for (pos = 0U; pos < info.size; pos += 64U) {
        err = os9k_read_at(pd, fd_lsn, pos, entry, sizeof(entry), &actual);
        if (err != ERR_OK || actual != sizeof(entry)) return err != ERR_OK ? err : ERR_PARAM;
        if (q9_rbf_decode_dirent(&volume, entry, sizeof(entry), decoded, sizeof(decoded), &child))
            return ERR_PARAM;
        if (!decoded[0]) continue;
        for (i = 0U; i < len && decoded[i] && to_lower(decoded[i]) == to_lower(name[i]); ++i) {}
        if (i == len && decoded[i] == 0) { *out_fd = child; return ERR_OK; }
    }
    return ERR_PNNF;
}

// Frees the clusters of count sectors from lsn on, each cluster once.
static void bitmap_free_range(Q9_DevList *dev, uint32_t dd_tot, uint32_t dd_cluster,
                              uint32_t lsn, uint32_t count)
{
    uint32_t k;

    for (k = 0U; k < count; ++k) {
        if (k == 0U || (lsn + k) % dd_cluster == 0U)
            (void)bitmap_free(dev, dd_tot, dd_cluster, lsn + k);
    }
}

// Adds one zeroed sector to the end of a classic file. The rest of the file's last cluster comes
// first (it belongs to the file already); then a new cluster, merged into the last segment when
// it follows directly, else in a new segment. The descriptor is written back.
static uint32_t fd_append_sector(Q9_DevList *dev, uint32_t dd_tot, uint32_t dd_map,
                                 uint32_t dd_cluster, uint32_t fd_lsn, uint8_t *fd,
                                 uint32_t *out_lsn)
{
    uint32_t new_lsn = 0U;
    uint32_t err;
    uint32_t used = 0U;                             // segments in use
    uint32_t poff = 0U;
    uint32_t plsn = 0U;
    uint32_t pcnt = 0U;
    uint8_t zsec[Q9RBF_SEC_SIZE];

    while (used < Q9RBF_FD_MAX_SEGS &&
           be16(fd, Q9RBF_FD_SEG_OFF + used * Q9RBF_FD_SEG_SIZE + 3U) != 0U)
        ++used;
    if (used != 0U) {
        poff = Q9RBF_FD_SEG_OFF + (used - 1U) * Q9RBF_FD_SEG_SIZE;
        plsn = be24(fd, poff);
        pcnt = be16(fd, poff + 3U);
    }
    zero_mem(zsec, sizeof(zsec));
    if (used != 0U && (plsn + pcnt) % dd_cluster != 0U && pcnt < 0xFFFFU &&
        plsn + pcnt < dd_tot) {                     // rest of the file's last cluster
        err = sec_write(dev, plsn + pcnt, zsec);
        if (err != ERR_OK)
            return err;
        put_be16(fd, poff + 3U, (uint16_t)(pcnt + 1U));
        err = sec_write(dev, fd_lsn, fd);
        if (err == ERR_OK)
            *out_lsn = plsn + pcnt;
        return err;
    }
    err = bitmap_alloc(dev, dd_tot, dd_map, dd_cluster, &new_lsn);
    if (err != ERR_OK)
        return err;
    err = sec_write(dev, new_lsn, zsec);
    if (err != ERR_OK) {
        (void)bitmap_free(dev, dd_tot, dd_cluster, new_lsn);
        return err;
    }
    if (used != 0U && plsn + pcnt == new_lsn && pcnt < 0xFFFFU) {
        put_be16(fd, poff + 3U, (uint16_t)(pcnt + 1U));
    } else if (used < Q9RBF_FD_MAX_SEGS) {
        put_be24(fd, Q9RBF_FD_SEG_OFF + used * Q9RBF_FD_SEG_SIZE, new_lsn);
        put_be16(fd, Q9RBF_FD_SEG_OFF + used * Q9RBF_FD_SEG_SIZE + 3U, 1U);
    } else {
        (void)bitmap_free(dev, dd_tot, dd_cluster, new_lsn);
        return ERR_FULL;                            // segment list full
    }
    err = sec_write(dev, fd_lsn, fd);
    if (err == ERR_OK)
        *out_lsn = new_lsn;
    return err;
}

static char to_lower(char c)
{
    if (c >= 'A' && c <= 'Z')
        return (char)(c - 'A' + 'a');
    return c;
}

// Compare an RBF bit-7 terminated directory entry name against a slice [name, name+len).
static int dir_name_match(const uint8_t *ent, const char *name, uint32_t len)
{
    uint32_t i;

    if (ent[0] == 0U || len == 0U || len > Q9RBF_DIR_NAME_MAX)
        return 0;
    for (i = 0U; i < Q9RBF_DIR_NAME_MAX; ++i) {
        uint8_t b = ent[i];
        char c = (char)(b & 0x7FU);
        int last = (b & 0x80U) != 0U;
        if (i >= len || to_lower(c) != to_lower(name[i]))
            return 0;
        if (last)
            return (i + 1U) == len;
    }
    return 0;
}

static void dir_encode_name(uint8_t *ent, const char *name, uint32_t len)
{
    uint32_t i;

    zero_mem(ent, Q9RBF_DIR_ENT_SIZE);
    if (len > Q9RBF_DIR_NAME_MAX)
        len = Q9RBF_DIR_NAME_MAX;
    for (i = 0U; i < len; ++i)
        ent[i] = (uint8_t)name[i];
    if (len > 0U)
        ent[len - 1U] |= 0x80U;
}

// Find a name inside directory dir_fd_lsn. Optionally returns entry's sector LSN and byte offset.
static uint32_t dir_find(Q9_DevList *dev, uint32_t dir_fd_lsn, const char *name, uint32_t len,
                         uint32_t *out_fd_lsn, uint32_t *out_sec_lsn, uint32_t *out_ent_off)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t dsize;
    uint32_t pos = 0U;
    uint32_t err = sec_read(dev, dir_fd_lsn, fd);

    if (err != ERR_OK)
        return err;
    if ((fd[0] & Q9RBF_ATT_DIR) == 0U)
        return ERR_PNNF;
    dsize = be32(fd, 0x09U);

    while (pos < dsize) {
        uint32_t lsec = pos / Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        uint32_t off;
        err = fd_map_sector(fd, lsec, &plsn);
        if (err != ERR_OK)
            break;
        err = sec_read(dev, plsn, sec);
        if (err != ERR_OK)
            return err;
        for (off = 0U; off < Q9RBF_SEC_SIZE && pos + off < dsize; off += Q9RBF_DIR_ENT_SIZE) {
            if (dir_name_match(sec + off, name, len)) {
                if (out_fd_lsn != 0)
                    *out_fd_lsn = be24(sec + off, 29U);
                if (out_sec_lsn != 0)
                    *out_sec_lsn = plsn;
                if (out_ent_off != 0)
                    *out_ent_off = off;
                return ERR_OK;
            }
        }
        pos += Q9RBF_SEC_SIZE;
    }
    return ERR_PNNF;
}

// Insert a new 32-byte entry (name -> child_fd_lsn) into directory dir_fd_lsn.
static uint32_t dir_add(Q9_DevList *dev, uint32_t dd_tot, uint32_t dd_map, uint32_t dd_cluster,
                        uint32_t dir_fd_lsn, const char *name, uint32_t len,
                        uint32_t child_fd_lsn)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t dsize;
    uint32_t pos = 0U;
    uint32_t err = sec_read(dev, dir_fd_lsn, fd);

    if (err != ERR_OK)
        return err;
    dsize = be32(fd, 0x09U);

    // Search for a free slot in existing directory data.
    while (pos < dsize) {
        uint32_t lsec = pos / Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        uint32_t off;
        if (fd_map_sector(fd, lsec, &plsn) != ERR_OK)
            break;
        err = sec_read(dev, plsn, sec);
        if (err != ERR_OK)
            return err;
        for (off = 0U; off < Q9RBF_SEC_SIZE && pos + off < dsize; off += Q9RBF_DIR_ENT_SIZE) {
            if (sec[off] == 0U) {
                dir_encode_name(sec + off, name, len);
                put_be24(sec + off, 29U, child_fd_lsn);
                return sec_write(dev, plsn, sec);
            }
        }
        pos += Q9RBF_SEC_SIZE;
    }

    // Append at dsize (allocating a new sector if needed).
    {
        uint32_t lsec = dsize / Q9RBF_SEC_SIZE;
        uint32_t off = dsize % Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        if (fd_map_sector(fd, lsec, &plsn) != ERR_OK) {
            err = fd_append_sector(dev, dd_tot, dd_map, dd_cluster, dir_fd_lsn, fd, &plsn);
            if (err != ERR_OK)
                return err;
        }
        err = sec_read(dev, plsn, sec);
        if (err != ERR_OK)
            return err;
        dir_encode_name(sec + off, name, len);
        put_be24(sec + off, 29U, child_fd_lsn);
        err = sec_write(dev, plsn, sec);
        if (err != ERR_OK)
            return err;
        put_be32(fd, 0x09U, dsize + Q9RBF_DIR_ENT_SIZE);
        return sec_write(dev, dir_fd_lsn, fd);
    }
}

// Parse path name into starting directory FD and remaining components.
// If want_parent != 0, stops at parent directory and outputs final component [leaf, leaf_len].
static uint32_t resolve_path(Q9RBFX_PathDesc *pd, int want_parent,
                             uint32_t *out_fd, const char **leaf, uint32_t *leaf_len)
{
    const char *p = (const char *)pd->com.name;
    uint32_t cur_fd;

    if (p == 0 || p[0] == '\0')
        return ERR_BPNAM;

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

    if (*p == '\0') {
        if (want_parent)
            return ERR_BPNAM;
        *out_fd = cur_fd;
        return ERR_OK;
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
        if (slen == 0U)
            break;

        if (*p == '\0' && want_parent) {
            *out_fd = cur_fd;
            *leaf = seg;
            *leaf_len = slen;
            return ERR_OK;
        }
        err = pd->disk_format ? os9k_dir_find(pd, cur_fd, seg, slen, &next_fd) :
              dir_find(pd->com.dev, cur_fd, seg, slen, &next_fd, 0, 0);
        if (err != ERR_OK)
            return err;
        cur_fd = next_fd;
        if (*p == '\0')
            break;
    }
    *out_fd = cur_fd;
    return ERR_OK;
}

static uint32_t load_fd_into_pd(Q9RBFX_PathDesc *pd, uint32_t fd_lsn)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(pd->com.dev, fd_lsn, fd);

    if (err != ERR_OK)
        return err;
    pd->fd_lsn = fd_lsn;
    if (pd->disk_format) {
        q9_rbf_volume volume = os9k_volume(pd);
        q9_rbf_fd info;
        if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info)) return ERR_PARAM;
        pd->fd_att = info.directory ? Q9RBF_ATT_DIR : 0U;
        pd->is_dir = (uint8_t)info.directory;
        pd->file_size = info.size;
        pd->file_pos = 0U;
        return ERR_OK;
    }
    pd->fd_att = fd[0];
    pd->is_dir = ((fd[0] & Q9RBF_ATT_DIR) != 0U) ? 1U : 0U;
    pd->file_size = be32(fd, 0x09U);
    pd->file_pos = 0U;
    return ERR_OK;
}

static uint32_t rbf_attach(Q9_DevList *dev)
{
    Q9_RbfDrvDispatch *drv;
    uint32_t err;

    if (dev == 0 || dev->drv_module == 0 || dev->drv_static == 0)
        return ERR_UNKSVC;
    drv = (Q9_RbfDrvDispatch *)dev->drv_static;
    if (drv->magic != Q9_RBFDRV_MAGIC) {
        err = q9rbfx_drv_initcall((uint8_t *)dev->drv_module + dev->drv_module->exec,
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

static uint32_t rbf_detach(Q9_DevList *dev)
{
    Q9_RbfDrvDispatch *drv = drv_dispatch(dev);

    if (drv != 0 && dev->intended_users <= 1U && drv->term != 0)
        return drv->term((void *)(uintptr_t)dev->drv_globals, dev);
    return ERR_OK;
}

static uint32_t rbf_open(Q9RBFX_PathDesc *pd, int require_dir)
{
    uint32_t fd_lsn = 0U;
    uint32_t err = read_vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir, &pd->disk_format,
                                 &pd->dd_cluster);

    if (err != ERR_OK)
        return err;
    err = resolve_path(pd, 0, &fd_lsn, 0, 0);
    if (err != ERR_OK)
        return err;
    err = load_fd_into_pd(pd, fd_lsn);
    if (err != ERR_OK)
        return err;
    if (require_dir && !pd->is_dir)
        return ERR_DIR;
    return ERR_OK;
}

#include "q9rbf_os9000_write.h"

static uint32_t rbf_create(Q9RBFX_PathDesc *pd, int is_dir)
{
    uint32_t parent_fd = 0U;
    const char *leaf = 0;
    uint32_t leaf_len = 0U;
    uint32_t new_fd_lsn = 0U;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = read_vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir, &pd->disk_format,
                                 &pd->dd_cluster);

    if (err != ERR_OK)
        return err;
    err = resolve_path(pd, 1, &parent_fd, &leaf, &leaf_len);
    if (err != ERR_OK)
        return err;
    if (pd->disk_format) {
        err = os9k_create(pd, parent_fd, leaf, leaf_len, is_dir, &new_fd_lsn);
        return err != ERR_OK ? err : load_fd_into_pd(pd, new_fd_lsn);
    }
    if (dir_find(pd->com.dev, parent_fd, leaf, leaf_len, 0, 0, 0) == ERR_OK)
        return ERR_CEF;

    err = bitmap_alloc(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, &new_fd_lsn);
    if (err != ERR_OK)
        return err;

    zero_mem(fd, sizeof(fd));
    fd[0] = is_dir ? (uint8_t)(Q9RBF_ATT_DIR | 0x3FU) : 0x3FU;
    fd[8] = 1U;                         // FD_LNK = 1
    if (is_dir) {
        uint32_t data_lsn = 0U;
        uint8_t dsec[Q9RBF_SEC_SIZE];
        err = bitmap_alloc(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, &data_lsn);
        if (err != ERR_OK) {
            (void)bitmap_free(pd->com.dev, pd->dd_tot, pd->dd_cluster, new_fd_lsn);
            return err;
        }
        zero_mem(dsec, sizeof(dsec));
        dir_encode_name(dsec + 0U, "..", 2U);
        put_be24(dsec + 0U, 29U, parent_fd);
        dir_encode_name(dsec + 32U, ".", 1U);
        put_be24(dsec + 32U, 29U, new_fd_lsn);
        err = sec_write(pd->com.dev, data_lsn, dsec);
        if (err != ERR_OK)
            return err;
        put_be32(fd, 0x09U, 64U);       // 2 entries: ".." and "."
        put_be24(fd, Q9RBF_FD_SEG_OFF, data_lsn);
        put_be16(fd, Q9RBF_FD_SEG_OFF + 3U, 1U);
    }
    err = sec_write(pd->com.dev, new_fd_lsn, fd);
    if (err != ERR_OK)
        return err;
    err = dir_add(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, parent_fd, leaf, leaf_len,
                  new_fd_lsn);
    if (err != ERR_OK)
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
    uint32_t err = read_vol_info(pd->com.dev, &pd->dd_tot, &pd->dd_map, &pd->dd_dir, &pd->disk_format,
                                 &pd->dd_cluster);

    if (err != ERR_OK)
        return err;
    err = resolve_path(pd, 1, &parent_fd, &leaf, &leaf_len);
    if (err != ERR_OK)
        return err;
    if (pd->disk_format)
        return os9k_delete(pd, parent_fd, leaf, leaf_len);
    err = dir_find(pd->com.dev, parent_fd, leaf, leaf_len, &child_fd, &ent_sec, &ent_off);
    if (err != ERR_OK)
        return err;

    err = sec_read(pd->com.dev, child_fd, fd);
    if (err != ERR_OK)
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
    if (err != ERR_OK)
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
        return ERR_BMODE;
    if (pd->file_pos >= pd->file_size) {
        q9_putle32(block, Q9_IO_READ_COUNT, 0U);
        return ERR_EOF;
    }
    if (pd->disk_format) {
        uint32_t i;
        err = os9k_read_at(pd, pd->fd_lsn, pd->file_pos, buf, want, &got);
        if (err != ERR_OK) return err;
        if (line_mode) {
            for (i = 0U; i < got; ++i) {
                if (buf[i] == '\r' || buf[i] == '\n') { got = i + 1U; break; }
            }
        }
        pd->file_pos += got;
        q9_putle32(block, Q9_IO_READ_COUNT, got);
        return (got == 0U && want > 0U) ? ERR_EOF : ERR_OK;
    }
    err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != ERR_OK)
        return err;
    pd->file_size = be32(fd, 0x09U);

    while (got < want && pd->file_pos < pd->file_size) {
        uint32_t lsec = pd->file_pos / Q9RBF_SEC_SIZE;
        uint32_t off = pd->file_pos % Q9RBF_SEC_SIZE;
        uint8_t ch;

        if (lsec != cached_lsec) {
            uint32_t plsn = 0U;
            err = fd_map_sector(fd, lsec, &plsn);
            if (err != ERR_OK)
                break;
            err = sec_read(pd->com.dev, plsn, sec);
            if (err != ERR_OK)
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
    return (got == 0U && want > 0U) ? ERR_EOF : ERR_OK;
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
    if (err != ERR_OK) {
        *out_sent = sent;
        return err;
    }
    pd->file_size = be32(fd, 0x09U);

    while (sent < want) {
        uint32_t lsec = pd->file_pos / Q9RBF_SEC_SIZE;
        uint32_t off = pd->file_pos % Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        int stop = 0;

        while (fd_map_sector(fd, lsec, &plsn) != ERR_OK) {
            err = fd_append_sector(pd->com.dev, pd->dd_tot, pd->dd_map, pd->dd_cluster, pd->fd_lsn,
                                   fd, &plsn);
            if (err != ERR_OK) {
                *out_sent = sent;
                return err;
            }
        }
        err = sec_read(pd->com.dev, plsn, sec);
        if (err != ERR_OK) {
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
        if (err != ERR_OK) {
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

static uint32_t rbf_write(uint8_t *block, Q9RBFX_PathDesc *pd, int line_mode)
{
    const uint8_t *buf = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_WRITE_BUFFER);
    uint32_t want = q9_getle32(block, Q9_IO_WRITE_COUNT);
    uint32_t sent = 0U;
    uint32_t err;

    if ((pd->com.mode & MODE_WRITE) == 0U || pd->is_dir)
        return ERR_BMODE;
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
        q9_putle32(block, Q9_IO_WRITE_COUNT, done);
        if (err == ERR_OK && done)
            err = os9k_touch(pd, pd->fd_lsn);
        return err;
    }
    err = classic_write(pd, buf, want, line_mode, &sent);
    q9_putle32(block, Q9_IO_WRITE_COUNT, sent);
    return err;
}

static uint32_t rbf_seek(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    pd->file_pos = q9_getle32(block, Q9_IO_SEEK_OFFSET);
    return ERR_OK;
}

static uint32_t rbf_getstat(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_GETSTAT_CODE);
    uint8_t *param = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM);
    uint32_t i;

    if (code == SS_OPT) {
        if (param == 0)
            return ERR_PARAM;
        zero_mem(param, 32U);
        param[0] = (uint8_t)Q9_DT_RBF;
        return ERR_OK;
    }
    if (code == SS_FD || code == SS_FDINF) {
        uint8_t fd[Q9RBF_SEC_SIZE];
        uint32_t lsn, err;
        if (param == 0) return ERR_PARAM;
        lsn = code == SS_FD ? pd->fd_lsn : q9_getle32(param, 0U);
        if (lsn == 0U || lsn >= pd->dd_tot) return ERR_PARAM;
        err = sec_read(pd->com.dev, lsn, fd);
        if (err != ERR_OK) return err;
        for (i = 0U; i < 256U; ++i) param[i + (code == SS_FDINF ? 4U : 0U)] = fd[i];
        return ERR_OK;
    }
    if (code == SS_SIZE) {
        if (param == 0)
            return ERR_PARAM;
        q9_putle32(param, 0U, pd->file_size);
        return ERR_OK;
    }
    if (code == SS_POS) {
        if (param == 0)
            return ERR_PARAM;
        q9_putle32(param, 0U, pd->file_pos);
        return ERR_OK;
    }
    if (code == SS_EOF)
        return (pd->file_pos >= pd->file_size) ? ERR_EOF : ERR_OK;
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

static uint32_t rbf_setstat(uint8_t *block, Q9RBFX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_SETSTAT_CODE);
    const uint8_t *param = (const uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_SETSTAT_PARAM);

    if (pd->disk_format) return os9k_setstat(pd, code, param);

    if (code == SS_RENAME) {
        uint32_t lengths[2], which, i, child, sector, offset, other, error;
        uint8_t data[Q9RBF_SEC_SIZE];
        if (param == 0 || !pd->is_dir || !(pd->com.mode & MODE_WRITE))
            return ERR_BMODE;
        for (which = 0U; which < 2U; ++which) {
            const uint8_t *name = param + which * 64U;
            for (i = 0U; i <= Q9RBF_DIR_NAME_MAX && name[i] != 0U; ++i)
                if (name[i] < 33U || name[i] >= 127U || name[i] == '/') return ERR_BPNAM;
            if (i == 0U || i > Q9RBF_DIR_NAME_MAX ||
                (name[0] == '.' && (i == 1U || (i == 2U && name[1] == '.')))) return ERR_BPNAM;
            lengths[which] = i;
        }
        error = dir_find(pd->com.dev, pd->fd_lsn, (const char *)param, lengths[0], &child, &sector, &offset);
        if (error != ERR_OK) return error;
        error = dir_find(pd->com.dev, pd->fd_lsn, (const char *)param + 64U, lengths[1], &other, 0, 0);
        if (error == ERR_OK && other != child) return ERR_CEF;
        if (error != ERR_OK && error != ERR_PNNF) return error;
        error = sec_read(pd->com.dev, sector, data);
        if (error != ERR_OK) return error;
        dir_encode_name(data + offset, (const char *)param + 64U, lengths[1]);
        put_be24(data + offset, 29U, child);
        return sec_write(pd->com.dev, sector, data);
    }
    if (code == SS_SIZE) {
        uint8_t fd[Q9RBF_SEC_SIZE];
        uint32_t new_sz;
        uint32_t err;
        if (param == 0 || pd->is_dir)
            return ERR_PARAM;
        new_sz = q9_getle32(param, 0U);
        err = sec_read(pd->com.dev, pd->fd_lsn, fd);
        if (err != ERR_OK)
            return err;
        pd->file_size = new_sz;
        put_be32(fd, 0x09U, new_sz);
        return sec_write(pd->com.dev, pd->fd_lsn, fd);
    }
    return ERR_UNKSVC;
}

uint32_t q9rbfx_dispatch(Q9RBFX_State *st, uint32_t index, uint8_t *block, void *arg)
{
    (void)st;
    if (index == Q9_FM_ATTACH)
        return rbf_attach((Q9_DevList *)arg);
    if (index == Q9_FM_DETACH)
        return rbf_detach((Q9_DevList *)arg);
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
        return ERR_OK;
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
    return ERR_UNKSVC;
}

#pragma GCC visibility pop
