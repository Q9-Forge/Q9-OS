/* RBF disk format and traversal. Supply rbf_device, sec_read and sec_write
 * before including this file. No kernel, path layout or CPU dependencies. */
#ifndef Q9_RBF_VOLUME_H
#define Q9_RBF_VOLUME_H
#include <stdint.h>
#include "../../../include/q9directory.h"

#define Q9RBF_SEC_SIZE      512U        // logical/physical sector size in bytes
#define Q9RBF_DIR_ENT_SIZE  32U         // bytes per directory entry
#define Q9RBF_DIR_NAME_MAX  28U         // max filename characters
#define Q9RBF_FD_SEG_OFF    16U         // first segment entry offset in FD sector
#define Q9RBF_FD_SEG_SIZE   5U          // 3-byte BE LSN + 2-byte BE count
#define Q9RBF_FD_MAX_SEGS   96U         // max segment entries in 512-byte FD
#define Q9RBF_ATT_DIR       0x80U       // FD_ATT directory bit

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

static inline uint32_t read_vol_info(rbf_device *dev, uint32_t *dd_tot, uint32_t *dd_map,
                              uint32_t *dd_dir)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(dev, 0U, sec);

    if (err != ERR_OK)
        return err;
    *dd_tot = be24(sec, 0x00U);
    *dd_map = be16(sec, 0x04U);
    *dd_dir = be24(sec, 0x08U);
    if (*dd_tot < 4U || *dd_dir == 0U || *dd_dir >= *dd_tot)
        return ERR_PNNF;
    return ERR_OK;
}

// Allocate one free sector from the volume allocation bitmap (LSN 1..).
static inline uint32_t bitmap_alloc(rbf_device *dev, uint32_t dd_tot, uint32_t dd_map,
                             uint32_t *out_lsn)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t map_secs = (dd_map + Q9RBF_SEC_SIZE - 1U) / Q9RBF_SEC_SIZE;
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
                uint32_t lsn = (ms * Q9RBF_SEC_SIZE + b) * 8U + bit;
                if (lsn >= dd_tot)
                    return ERR_FULL;
                if ((sec[b] & mask) == 0U) {
                    sec[b] |= mask;
                    err = sec_write(dev, 1U + ms, sec);
                    if (err != ERR_OK)
                        return err;
                    *out_lsn = lsn;
                    return ERR_OK;
                }
            }
        }
    }
    return ERR_FULL;
}

static inline uint32_t bitmap_free(rbf_device *dev, uint32_t dd_tot, uint32_t lsn)
{
    uint8_t sec[Q9RBF_SEC_SIZE];
    uint32_t byte_idx = lsn >> 3;
    uint32_t map_sec = 1U + (byte_idx / Q9RBF_SEC_SIZE);
    uint32_t off = byte_idx % Q9RBF_SEC_SIZE;
    uint8_t mask = (uint8_t)(0x80U >> (lsn & 7U));
    uint32_t err;

    if (lsn == 0U || lsn >= dd_tot)
        return ERR_OK;
    err = sec_read(dev, map_sec, sec);
    if (err != ERR_OK)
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
            return ERR_OK;
        }
        acc += seg_cnt;
    }
    return ERR_EOF;
}

// Append one newly allocated sector to a file descriptor (coalescing contiguous segments).
static inline uint32_t fd_append_sector(rbf_device *dev, uint32_t dd_tot, uint32_t dd_map,
                                 uint32_t fd_lsn, uint8_t *fd, uint32_t *out_lsn)
{
    uint32_t new_lsn = 0U;
    uint32_t err;
    uint32_t i;
    uint8_t zsec[Q9RBF_SEC_SIZE];

    err = bitmap_alloc(dev, dd_tot, dd_map, &new_lsn);
    if (err != ERR_OK)
        return err;
    zero_mem(zsec, sizeof(zsec));
    err = sec_write(dev, new_lsn, zsec);
    if (err != ERR_OK)
        return err;

    for (i = 0U; i < Q9RBF_FD_MAX_SEGS; ++i) {
        uint32_t off = Q9RBF_FD_SEG_OFF + i * Q9RBF_FD_SEG_SIZE;
        uint32_t seg_lsn = be24(fd, off);
        uint32_t seg_cnt = be16(fd, off + 3U);
        if (seg_cnt == 0U) {
            if (i > 0U) {
                uint32_t poff = Q9RBF_FD_SEG_OFF + (i - 1U) * Q9RBF_FD_SEG_SIZE;
                uint32_t plsn = be24(fd, poff);
                uint32_t pcnt = be16(fd, poff + 3U);
                if (plsn + pcnt == new_lsn && pcnt < 0xFFFFU) {
                    put_be16(fd, poff + 3U, (uint16_t)(pcnt + 1U));
                    err = sec_write(dev, fd_lsn, fd);
                    if (err == ERR_OK)
                        *out_lsn = new_lsn;
                    return err;
                }
            }
            put_be24(fd, off, new_lsn);
            put_be16(fd, off + 3U, 1U);
            err = sec_write(dev, fd_lsn, fd);
            if (err == ERR_OK)
                *out_lsn = new_lsn;
            return err;
        }
        (void)seg_lsn;
    }
    (void)bitmap_free(dev, dd_tot, new_lsn);
    return ERR_FULL;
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
static inline uint32_t dir_add(rbf_device *dev, uint32_t dd_tot, uint32_t dd_map,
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
        if (fd_map_sector(fd, lsec, &plsn) != ERR_OK) {
            err = fd_append_sector(dev, dd_tot, dd_map, dir_fd_lsn, fd, &plsn);
            if (err != ERR_OK)
                return err;
        }
        err = sec_read(dev, plsn, sec);
        if (err != ERR_OK)
            return err;
        q9_directory_record(sec + off, name, len, child_fd_lsn);
        err = sec_write(dev, plsn, sec);
        if (err != ERR_OK)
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
        if (slen > Q9RBF_DIR_NAME_MAX) return ERR_BPNAM;
        if (slen == 0U)
            break;

        if (*p == '\0' && want_parent) {
            *out_fd = cur_fd;
            *leaf = seg;
            *leaf_len = slen;
            return ERR_OK;
        }
        err = dir_find(dev, cur_fd, seg, slen, &next_fd, 0, 0);
        if (err != ERR_OK)
            return err;
        cur_fd = next_fd;
        if (*p == '\0')
            break;
    }
    *out_fd = cur_fd;
    return ERR_OK;
}

#endif
