//-------------------------------------------------------------------------------------------------
// File:         volume.h
//
// Description:  Classic RBF disk format and traversal: identification sector, allocation bitmap
//               with one bit per cluster of DD_BIT sectors, segment lists, 32-byte directory
//               records and path walk over sector reads and writes. Supply rbf_device, sec_read
//               and sec_write before including this file. No kernel, path layout or CPU
//               dependencies.
// Owner:        gud / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-13| 0.10| Initial version: disk code of q9rbf.c for host tests                     | gud
// 26-12-13| 0.11| Clusters (DD_BIT): bitmap, segments and freeing per cluster              | cla
//---------+-----+--------------------------------------------------------------------------+------
#ifndef Q9_RBF_VOLUME_H
#define Q9_RBF_VOLUME_H
#include "../../../include/q9errno.h"
#include <stdint.h>
#include "../../../include/q9directory.h"

#define Q9RBF_SEC_SIZE      512U        // logical/physical sector size in bytes
#define Q9RBF_DIR_ENT_SIZE  32U         // bytes per directory entry
#define Q9RBF_DIR_NAME_MAX  28U         // max filename characters
#define Q9RBF_FD_SEG_OFF    16U         // first segment entry offset in FD sector
#define Q9RBF_FD_SEG_SIZE   5U          // 3-byte BE LSN + 2-byte BE count
#define Q9RBF_FD_MAX_SEGS   96U         // max segment entries in 512-byte FD
#define Q9RBF_ATT_DIR       0x80U       // FD_ATT directory bit


static inline uint16_t be16(const uint8_t *p, uint32_t off)
{
    return (uint16_t)(((uint16_t)p[off] << 8) | p[off + 1U]);
}

static inline uint32_t be24(const uint8_t *p, uint32_t off)
{
    return ((uint32_t)p[off] << 16) | ((uint32_t)p[off + 1U] << 8) | p[off + 2U];
}

static inline uint32_t be32(const uint8_t *p, uint32_t off)
{
    return ((uint32_t)be16(p, off) << 16) | be16(p, off + 2U);
}

static inline void put_be16(uint8_t *p, uint32_t off, uint16_t v)
{
    p[off + 0U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 1U] = (uint8_t)(v & 0xFFU);
}

static inline void put_be24(uint8_t *p, uint32_t off, uint32_t v)
{
    p[off + 0U] = (uint8_t)((v >> 16) & 0xFFU);
    p[off + 1U] = (uint8_t)((v >> 8) & 0xFFU);
    p[off + 2U] = (uint8_t)(v & 0xFFU);
}

static inline void put_be32(uint8_t *p, uint32_t off, uint32_t v)
{
    put_be16(p, off, (uint16_t)(v >> 16));
    put_be16(p, off + 2U, (uint16_t)(v & 0xFFFFU));
}

static inline void zero_mem(void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t i;

    for (i = 0U; i < n; ++i)
        p[i] = 0U;
}

#define Q9RBF_DD_BIT        0x06U       // u16 BE sectors per cluster of the bitmap, 0 = 1

// Classic identification sector (LSN 0) already read into sec: total sectors, bitmap size in
// bytes, root directory FD and sectors per bitmap bit.
static inline uint32_t parse_vol_info(const uint8_t *sec, uint32_t *dd_tot, uint32_t *dd_map,
                                      uint32_t *dd_dir, uint32_t *dd_cluster)
{
    *dd_tot = be24(sec, 0x00U);
    *dd_map = be16(sec, 0x04U);
    *dd_dir = be24(sec, 0x08U);
    *dd_cluster = be16(sec, Q9RBF_DD_BIT) ? be16(sec, Q9RBF_DD_BIT) : 1U;
    if (*dd_tot < 4U || *dd_dir == 0U || *dd_dir >= *dd_tot)
        return Q9_ERR_PNNF;
    return Q9_ERR_OK;
}

static inline uint32_t read_vol_info(rbf_device *dev, uint32_t *dd_tot, uint32_t *dd_map,
                                     uint32_t *dd_dir, uint32_t *dd_cluster)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(dev, 0U, sec);

    if (err != Q9_ERR_OK)
        return err;
    return parse_vol_info(sec, dd_tot, dd_map, dd_dir, dd_cluster);
}

// Allocate one free sector from the volume allocation bitmap (LSN 1..).
// Classic bitmap: one bit per cluster of dd_cluster sectors, from LSN 1 on. Allocates the first
// free cluster that lies completely inside the volume; out_lsn is its first sector.
static inline uint32_t bitmap_alloc(rbf_device *dev, uint32_t dd_tot, uint32_t dd_map,
                             uint32_t dd_cluster, uint32_t *out_lsn)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t map_secs = (dd_map + Q9RBF_SEC_SIZE - 1U) / Q9RBF_SEC_SIZE;
    uint32_t clusters = dd_tot / dd_cluster;       // a partial last cluster is not used
    uint32_t ms;

    for (ms = 0U; ms < map_secs; ++ms) {
        uint32_t err = sec_read(dev, 1U + ms, sec);
        uint32_t b;
        if (err != Q9_ERR_OK)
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
                    return Q9_ERR_FULL;
                if ((sec[b] & mask) == 0U) {
                    sec[b] |= mask;
                    err = sec_write(dev, 1U + ms, sec);
                    if (err != Q9_ERR_OK)
                        return err;
                    *out_lsn = cluster * dd_cluster;
                    return Q9_ERR_OK;
                }
            }
        }
    }
    return Q9_ERR_FULL;
}

// Clears the bit of the cluster that holds lsn.
static inline uint32_t bitmap_free(rbf_device *dev, uint32_t dd_tot, uint32_t dd_cluster, uint32_t lsn)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t cluster = lsn / dd_cluster;
    uint32_t byte_idx = cluster >> 3;
    uint32_t map_sec = 1U + (byte_idx / Q9RBF_SEC_SIZE);
    uint32_t off = byte_idx % Q9RBF_SEC_SIZE;
    uint8_t mask = (uint8_t)(0x80U >> (cluster & 7U));
    uint32_t err;

    if (cluster == 0U || lsn >= dd_tot)
        return Q9_ERR_OK;
    err = sec_read(dev, map_sec, sec);
    if (err != Q9_ERR_OK)
        return err;
    sec[off] &= (uint8_t)(~mask);
    return sec_write(dev, map_sec, sec);
}

// Map logical sector index within a file descriptor to physical LSN.
static inline uint32_t fd_map_sector(const uint8_t *fd, uint32_t logical_sec, uint32_t *out_lsn)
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
            return Q9_ERR_OK;
        }
        acc += seg_cnt;
    }
    return Q9_ERR_EOF;
}

// Frees the clusters of count sectors from lsn on, each cluster once.
static inline void bitmap_free_range(rbf_device *dev, uint32_t dd_tot, uint32_t dd_cluster,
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
static inline uint32_t fd_append_sector(rbf_device *dev, uint32_t dd_tot, uint32_t dd_map,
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
        if (err != Q9_ERR_OK)
            return err;
        put_be16(fd, poff + 3U, (uint16_t)(pcnt + 1U));
        err = sec_write(dev, fd_lsn, fd);
        if (err == Q9_ERR_OK)
            *out_lsn = plsn + pcnt;
        return err;
    }
    err = bitmap_alloc(dev, dd_tot, dd_map, dd_cluster, &new_lsn);
    if (err != Q9_ERR_OK)
        return err;
    err = sec_write(dev, new_lsn, zsec);
    if (err != Q9_ERR_OK) {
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
        return Q9_ERR_FULL;                            // segment list full
    }
    err = sec_write(dev, fd_lsn, fd);
    if (err == Q9_ERR_OK)
        *out_lsn = new_lsn;
    return err;
}

static inline char to_lower(char c)
{
    if (c >= 'A' && c <= 'Z')
        return (char)(c - 'A' + 'a');
    return c;
}

// Compare an RBF bit-7 terminated directory entry name against a slice [name, name+len).
static inline int dir_name_match(const uint8_t *ent, const char *name, uint32_t len)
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

// Find a name inside directory dir_fd_lsn. Optionally returns entry's sector LSN and byte offset.
static inline uint32_t dir_find(rbf_device *dev, uint32_t dir_fd_lsn, const char *name, uint32_t len,
                         uint32_t *out_fd_lsn, uint32_t *out_sec_lsn, uint32_t *out_ent_off)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t dsize;
    uint32_t pos = 0U;
    uint32_t err = sec_read(dev, dir_fd_lsn, fd);

    if (err != Q9_ERR_OK)
        return err;
    if ((fd[0] & Q9RBF_ATT_DIR) == 0U)
        return Q9_ERR_PNNF;
    dsize = be32(fd, 0x09U);

    while (pos < dsize) {
        uint32_t lsec = pos / Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        uint32_t off;
        err = fd_map_sector(fd, lsec, &plsn);
        if (err != Q9_ERR_OK)
            break;
        err = sec_read(dev, plsn, sec);
        if (err != Q9_ERR_OK)
            return err;
        for (off = 0U; off < Q9RBF_SEC_SIZE && pos + off < dsize; off += Q9RBF_DIR_ENT_SIZE) {
            if (dir_name_match(sec + off, name, len)) {
                if (out_fd_lsn != 0)
                    *out_fd_lsn = be24(sec + off, 29U);
                if (out_sec_lsn != 0)
                    *out_sec_lsn = plsn;
                if (out_ent_off != 0)
                    *out_ent_off = off;
                return Q9_ERR_OK;
            }
        }
        pos += Q9RBF_SEC_SIZE;
    }
    return Q9_ERR_PNNF;
}

// Insert a new 32-byte entry (name -> child_fd_lsn) into directory dir_fd_lsn.
static inline uint32_t dir_add(rbf_device *dev, uint32_t dd_tot, uint32_t dd_map, uint32_t dd_cluster,
                        uint32_t dir_fd_lsn, const char *name, uint32_t len,
                        uint32_t child_fd_lsn)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t dsize;
    uint32_t pos = 0U;
    uint32_t err = sec_read(dev, dir_fd_lsn, fd);

    if (err != Q9_ERR_OK)
        return err;
    dsize = be32(fd, 0x09U);

    // Search for a free slot in existing directory data.
    while (pos < dsize) {
        uint32_t lsec = pos / Q9RBF_SEC_SIZE;
        uint32_t plsn = 0U;
        uint32_t off;
        if (fd_map_sector(fd, lsec, &plsn) != Q9_ERR_OK)
            break;
        err = sec_read(dev, plsn, sec);
        if (err != Q9_ERR_OK)
            return err;
        for (off = 0U; off < Q9RBF_SEC_SIZE && pos + off < dsize; off += Q9RBF_DIR_ENT_SIZE) {
            if (sec[off] == 0U) {
                q9_directory_record(sec + off, name, len, child_fd_lsn);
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
        if (fd_map_sector(fd, lsec, &plsn) != Q9_ERR_OK) {
            err = fd_append_sector(dev, dd_tot, dd_map, dd_cluster, dir_fd_lsn, fd, &plsn);
            if (err != Q9_ERR_OK)
                return err;
        }
        err = sec_read(dev, plsn, sec);
        if (err != Q9_ERR_OK)
            return err;
        q9_directory_record(sec + off, name, len, child_fd_lsn);
        err = sec_write(dev, plsn, sec);
        if (err != Q9_ERR_OK)
            return err;
        put_be32(fd, 0x09U, dsize + Q9RBF_DIR_ENT_SIZE);
        return sec_write(dev, dir_fd_lsn, fd);
    }
}

static inline uint32_t rbf_walk(rbf_device *dev, uint32_t cur_fd, const char *p,
                         int want_parent, uint32_t *out_fd,
                         const char **leaf, uint32_t *leaf_len)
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
        if (slen > Q9RBF_DIR_NAME_MAX) return Q9_ERR_BPNAM;
        if (slen == 0U)
            break;

        if (*p == '\0' && want_parent) {
            *out_fd = cur_fd;
            *leaf = seg;
            *leaf_len = slen;
            return Q9_ERR_OK;
        }
        err = dir_find(dev, cur_fd, seg, slen, &next_fd, 0, 0);
        if (err != Q9_ERR_OK)
            return err;
        cur_fd = next_fd;
        if (*p == '\0')
            break;
    }
    *out_fd = cur_fd;
    return Q9_ERR_OK;
}

#endif
