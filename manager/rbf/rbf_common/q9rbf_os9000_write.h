/* OS-9000 write primitives. Included by q9rbf.c after the read helpers. */
#ifndef Q9_RBF_OS9000_WRITE_H
#define Q9_RBF_OS9000_WRITE_H

/* Included by q9rbf.c: create, write and delete on OS-9000 volumes. Like the classic path, the
 * manager relies on the kernel running one manager service at a time; the rollbacks below only
 * cover failures of single block writes. */
static uint32_t os9k_store_fd(Q9RBFX_PathDesc *pd, uint32_t lsn, uint8_t *fd)
{
    uint32_t parity = 0xffffffffU, off;
    q9_rbf_put32(os9k_format(pd), fd + 4U, 0U);
    for (off = 0U; off < Q9RBF_SEC_SIZE; off += 4U) parity ^= q9_rbf_u32(os9k_format(pd), fd + off);
    q9_rbf_put32(os9k_format(pd), fd + 4U, parity);
    return sec_write(pd->com.dev, lsn, fd);
}

/* Resolve an already allocated file block. Continuation blocks are read but
 * never changed by this helper. */
static uint32_t os9k_map_block(Q9RBFX_PathDesc *pd, uint32_t fd_lsn,
                               uint32_t logical, uint32_t *physical)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t current = fd_lsn, chain = 0U, err, i;
    if (!current || current >= volume.blocks) return Q9_ERR_PARAM;
    err = sec_read(pd->com.dev, current, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || info.inline_data) return Q9_ERR_PARAM;
    for (;;) {
        for (i = 0U; i < (Q9RBF_SEC_SIZE - 56U) / 8U; ++i) {
            uint32_t start, count;
            if (q9_rbf_decode_segment(&volume, fd, sizeof(fd), i, &start, &count)) return Q9_ERR_PARAM;
            if (!count) break;
            if (logical < count) { *physical = start + logical; return Q9_ERR_OK; }
            logical -= count;
        }
        if (++chain > volume.blocks) return Q9_ERR_PARAM;
        err = os9k_next_fd(pd, fd_lsn, &current, fd);
        if (err != Q9_ERR_OK) return err;
    }
}

/* Locate the bitmap through its file descriptor rather than assuming physical
 * contiguity. Its size must cover the entire advertised volume. */
static uint32_t os9k_bitmap_block(Q9RBFX_PathDesc *pd, uint32_t index, uint32_t *physical)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t err = sec_read(pd->com.dev, pd->dd_map, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || info.directory || info.inline_data ||
        info.size < (pd->dd_tot / 8U + ((pd->dd_tot & 7U) != 0U))) return Q9_ERR_PARAM;
    return os9k_map_block(pd, pd->dd_map, index, physical);
}

static uint32_t os9k_bitmap_change(Q9RBFX_PathDesc *pd, uint32_t block, int used)
{
    uint8_t map[Q9RBF_SEC_SIZE];
    uint32_t map_lsn, byte = block / 8U, err;
    uint8_t mask;
    if (!block || block >= pd->dd_tot) return Q9_ERR_PARAM;
    err = os9k_bitmap_block(pd, byte / Q9RBF_SEC_SIZE, &map_lsn);
    if (err != Q9_ERR_OK) return err;
    err = sec_read(pd->com.dev, map_lsn, map);
    if (err != Q9_ERR_OK) return err;
    mask = (uint8_t)(0x80U >> (block & 7U));
    if (!!(map[byte % Q9RBF_SEC_SIZE] & mask) == !!used) return Q9_ERR_PARAM;
    if (used) map[byte % Q9RBF_SEC_SIZE] |= mask;
    else map[byte % Q9RBF_SEC_SIZE] &= (uint8_t)~mask;
    return sec_write(pd->com.dev, map_lsn, map);
}

static uint32_t os9k_alloc(Q9RBFX_PathDesc *pd, uint32_t *out)
{
    uint8_t map[Q9RBF_SEC_SIZE];
    uint32_t map_index, maps = (pd->dd_tot / (Q9RBF_SEC_SIZE * 8U)) +
                    ((pd->dd_tot % (Q9RBF_SEC_SIZE * 8U)) != 0U);
    for (map_index = 0U; map_index < maps; ++map_index) {
        uint32_t map_lsn, i, err = os9k_bitmap_block(pd, map_index, &map_lsn);
        if (err != Q9_ERR_OK) return err;
        err = sec_read(pd->com.dev, map_lsn, map);
        if (err != Q9_ERR_OK) return err;
        for (i = 0U; i < Q9RBF_SEC_SIZE; ++i) {
            uint32_t bit;
            if (map[i] == 0xffU) continue;
            for (bit = 0U; bit < 8U; ++bit) {
                uint32_t lsn = (map_index * Q9RBF_SEC_SIZE + i) * 8U + bit;
                uint8_t mask = (uint8_t)(0x80U >> bit);
                if (lsn >= pd->dd_tot) return Q9_ERR_FULL;
                if (!lsn || (map[i] & mask)) continue;
                map[i] |= mask;
                err = sec_write(pd->com.dev, map_lsn, map);
                if (err == Q9_ERR_OK) {
                    *out = lsn;
                } else {
                    /* No descriptor can reference this unpublished block.
                     * Undo the reservation if readback proves it was set.
                     * Allocation and rollback require exclusive serialization. */
                    uint8_t verify[Q9RBF_SEC_SIZE];
                    if (sec_read(pd->com.dev, map_lsn, verify) == Q9_ERR_OK &&
                        (verify[i] & mask) != 0U)
                        (void)os9k_bitmap_change(pd, lsn, 0);
                }
                return err;
            }
        }
    }
    return Q9_ERR_FULL;
}

/* Release a reserved block if a descriptor that should have published it reads back exactly as
 * before the failed write; otherwise it may be referenced and stays reserved. */
static void os9k_release_if_unchanged(Q9RBFX_PathDesc *pd, uint32_t fd_lsn, const uint8_t *old_fd,
                                      uint32_t block)
{
    uint8_t check[Q9RBF_SEC_SIZE];
    uint32_t i;
    if (sec_read(pd->com.dev, fd_lsn, check) != Q9_ERR_OK) return;
    for (i = 0U; i < Q9RBF_SEC_SIZE && check[i] == old_fd[i]; ++i) {}
    if (i == Q9RBF_SEC_SIZE) (void)os9k_bitmap_change(pd, block, 0);
}

/* Append a zeroed data block to a non-inline file. The block goes into the last descriptor of
 * the chain: it extends that descriptor's last segment when contiguous, else takes a free slot.
 * When the last descriptor is full, a continuation descriptor is added: fd_sync, parity and the
 * new segment, link_prev to the old last one and link_next to the root, as in the OS-9000
 * documentation (the information section is only valid in the root). Write order: data block,
 * new descriptor (not yet referenced), link_next of the old last one (publishes it), link_prev
 * of the root. Caller serializes allocation and descriptor changes. */
static uint32_t os9k_append_block(Q9RBFX_PathDesc *pd, uint32_t fd_lsn, uint32_t *out)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE], old_fd[Q9RBF_SEC_SIZE], ext[Q9RBF_SEC_SIZE];
    uint32_t err, i, slot = 0xffffffffU, previous = 0xffffffffU, lsn, last = fd_lsn;
    uint32_t chain = 0U, ext_lsn;
    err = sec_read(pd->com.dev, fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || info.inline_data) return Q9_ERR_PARAM;
    for (;;) {                                          /* last descriptor of the chain */
        if (++chain > volume.blocks) return Q9_ERR_PARAM;
        err = os9k_next_fd(pd, fd_lsn, &last, fd);
        if (err == Q9_ERR_EOF) break;
        if (err != Q9_ERR_OK) return err;
    }
    for (i = 0U; i < Q9RBF_SEC_SIZE; ++i) old_fd[i] = fd[i];
    for (i = 0U; i < OS9K_SEGMENTS; ++i) {
        uint32_t start, count;
        if (q9_rbf_decode_segment(&volume, fd, sizeof(fd), i, &start, &count)) return Q9_ERR_PARAM;
        if (!count) { slot = i; break; }
        previous = i;
    }
    err = os9k_alloc(pd, &lsn);
    if (err != Q9_ERR_OK) return err;
    zero_mem(ext, sizeof(ext));
    err = sec_write(pd->com.dev, lsn, ext);
    if (err != Q9_ERR_OK) {
        (void)os9k_bitmap_change(pd, lsn, 0);
        return err;
    }
    if (previous != 0xffffffffU) {
        uint32_t off = 48U + previous * 8U;
        uint32_t start = q9_rbf_u32(os9k_format(pd), fd + off), count = q9_rbf_u32(os9k_format(pd), fd + off + 4U);
        if (start + count == lsn && count != 0xffffffffU) {
            q9_rbf_put32(os9k_format(pd), fd + off + 4U, count + 1U);
            slot = 0xfffffffeU;                         /* merged, no new slot */
        }
    }
    if (slot != 0xffffffffU) {                          /* room in the last descriptor */
        if (slot != 0xfffffffeU) {
            q9_rbf_put32(os9k_format(pd), fd + 48U + slot * 8U, lsn);
            q9_rbf_put32(os9k_format(pd), fd + 52U + slot * 8U, 1U);
        }
        err = os9k_store_fd(pd, last, fd);
        if (err == Q9_ERR_OK) *out = lsn;
        else os9k_release_if_unchanged(pd, last, old_fd, lsn);
        return err;
    }
    err = os9k_alloc(pd, &ext_lsn);                     /* continuation descriptor */
    if (err != Q9_ERR_OK) {
        (void)os9k_bitmap_change(pd, lsn, 0);
        return err;
    }
    zero_mem(ext, sizeof(ext));
    q9_rbf_put32(os9k_format(pd), ext, 0xfdb0b0fdU);
    q9_rbf_put32(os9k_format(pd), ext + 48U, lsn);
    q9_rbf_put32(os9k_format(pd), ext + 52U, 1U);
    q9_rbf_put32(os9k_format(pd), ext + OS9K_LINK_PREV, last);
    q9_rbf_put32(os9k_format(pd), ext + OS9K_LINK_NEXT, fd_lsn);
    err = os9k_store_fd(pd, ext_lsn, ext);
    if (err != Q9_ERR_OK) {                                /* nothing refers to either block yet */
        (void)os9k_bitmap_change(pd, ext_lsn, 0);
        (void)os9k_bitmap_change(pd, lsn, 0);
        return err;
    }
    q9_rbf_put32(os9k_format(pd), fd + OS9K_LINK_NEXT, ext_lsn);
    if (last == fd_lsn) q9_rbf_put32(os9k_format(pd), fd + OS9K_LINK_PREV, ext_lsn);
    err = os9k_store_fd(pd, last, fd);
    if (err != Q9_ERR_OK) {
        uint8_t check[Q9RBF_SEC_SIZE];
        if (sec_read(pd->com.dev, last, check) == Q9_ERR_OK) {
            for (i = 0U; i < Q9RBF_SEC_SIZE && check[i] == old_fd[i]; ++i) {}
            if (i == Q9RBF_SEC_SIZE) {
                (void)os9k_bitmap_change(pd, ext_lsn, 0);
                (void)os9k_bitmap_change(pd, lsn, 0);
            }
        }
        return err;
    }
    if (last != fd_lsn) {                               /* back link of the root */
        err = sec_read(pd->com.dev, fd_lsn, fd);
        if (err != Q9_ERR_OK) return err;
        q9_rbf_put32(os9k_format(pd), fd + OS9K_LINK_PREV, ext_lsn);
        err = os9k_store_fd(pd, fd_lsn, fd);
        if (err != Q9_ERR_OK) return err;                  /* chain complete; only link_prev is stale */
    }
    *out = lsn;
    return Q9_ERR_OK;
}

/* Move an inline file into an ordinary data block before it grows past the
 * inline area. Caller serializes FD and allocation changes. */
static uint32_t os9k_expand_inline(Q9RBFX_PathDesc *pd, uint32_t fd_lsn,
                                   uint8_t *fd, uint32_t size)
{
    uint8_t old_fd[Q9RBF_SEC_SIZE], data[Q9RBF_SEC_SIZE];
    uint32_t i, block, err;
    if (size > Q9RBF_SEC_SIZE - 56U) return Q9_ERR_PARAM;
    for (i = 0U; i < Q9RBF_SEC_SIZE; ++i) old_fd[i] = fd[i];
    err = os9k_alloc(pd, &block);
    if (err != Q9_ERR_OK) return err;
    zero_mem(data, sizeof(data));
    for (i = 0U; i < size; ++i) data[i] = fd[48U + i];
    err = sec_write(pd->com.dev, block, data);
    if (err != Q9_ERR_OK) {
        (void)os9k_bitmap_change(pd, block, 0);
        return err;
    }
    for (i = 48U; i < Q9RBF_SEC_SIZE - 8U; ++i) fd[i] = 0U;
    q9_rbf_put32(os9k_format(pd), fd + 8U, q9_rbf_u32(os9k_format(pd), fd + 8U) & ~0x10000U);
    q9_rbf_put32(os9k_format(pd), fd + 48U, block);
    q9_rbf_put32(os9k_format(pd), fd + 52U, 1U);
    err = os9k_store_fd(pd, fd_lsn, fd);
    if (err != Q9_ERR_OK && sec_read(pd->com.dev, fd_lsn, data) == Q9_ERR_OK) {
        for (i = 0U; i < Q9RBF_SEC_SIZE && data[i] == old_fd[i]; ++i) {}
        if (i == Q9RBF_SEC_SIZE) (void)os9k_bitmap_change(pd, block, 0);
    }
    return err;
}

/* Write at pos (at most the current end: sparse writes are refused). Inline files move into a
 * data block when they outgrow the descriptor; descriptor chains grow as needed. actual is the
 * number of bytes written, also after an error. */
static uint32_t os9k_write_at(Q9RBFX_PathDesc *pd, uint32_t fd_lsn, uint32_t pos,
                              const uint8_t *src, uint32_t count, uint32_t *actual)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE], data[Q9RBF_SEC_SIZE];
    uint32_t err, next, done = 0U;
    *actual = 0U;
    if (!fd_lsn || fd_lsn >= volume.blocks || count > 0xffffffffU - pos) return Q9_ERR_PARAM;
    err = sec_read(pd->com.dev, fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info)) return Q9_ERR_PARAM;
    next = q9_rbf_u32(os9k_format(pd), fd + OS9K_LINK_NEXT);
    if (info.inline_data && next != fd_lsn) return Q9_ERR_PARAM;
    if (pos > info.size) return Q9_ERR_PARAM;
    if (info.inline_data) {
        uint32_t i;
        if (pos + count <= Q9RBF_SEC_SIZE - 56U) {
            for (i = 0U; i < count; ++i) fd[48U + pos + i] = src[i];
            if (pos + count > info.size) q9_rbf_put32(os9k_format(pd), fd + 20U, pos + count);
            if (!count) return Q9_ERR_OK;
            err = os9k_store_fd(pd, fd_lsn, fd);
            if (err == Q9_ERR_OK) *actual = count;
            return err;
        }
        err = os9k_expand_inline(pd, fd_lsn, fd, info.size);
        if (err != Q9_ERR_OK) return err;
    }
    while (done < count) {
        uint32_t lsn, off = (pos + done) % Q9RBF_SEC_SIZE;
        uint32_t logical = (pos + done) / Q9RBF_SEC_SIZE;
        uint32_t n = Q9RBF_SEC_SIZE - off, i;
        if (n > count - done) n = count - done;
        err = os9k_map_block(pd, fd_lsn, logical, &lsn);
        if (err == Q9_ERR_EOF) err = os9k_append_block(pd, fd_lsn, &lsn);
        if (err != Q9_ERR_OK) { *actual = done; return err; }
        err = sec_read(pd->com.dev, lsn, data);
        if (err != Q9_ERR_OK) { *actual = done; return err; }
        for (i = 0U; i < n; ++i) data[off + i] = src[done + i];
        err = sec_write(pd->com.dev, lsn, data);
        if (err != Q9_ERR_OK) { *actual = done; return err; }
        done += n;
        if (pos + done > info.size) {
            err = sec_read(pd->com.dev, fd_lsn, fd);
            if (err != Q9_ERR_OK) { *actual = done; return err; }
            q9_rbf_put32(os9k_format(pd), fd + 20U, pos + done);
            err = os9k_store_fd(pd, fd_lsn, fd);
            if (err != Q9_ERR_OK) { *actual = done; return err; }
            info.size = pos + done;
        }
    }
    *actual = done;
    return Q9_ERR_OK;
}

/* Add one native 64-byte entry. The caller must hold the volume lock across
 * lookup and insertion, and must already have initialized the child FD. */
static uint32_t os9k_dir_insert(Q9RBFX_PathDesc *pd, uint32_t parent,
                                const char *name, uint32_t len, uint32_t child)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE], entry[64];
    uint32_t i, pos, actual, found, err, slot = 0xffffffffU;
    if (!name || !len || len > Q9RBF_OS9K_NAME_MAX || !child || child >= volume.blocks ||
        (len == 1U && name[0] == '.') ||
        (len == 2U && name[0] == '.' && name[1] == '.')) return Q9_ERR_BPNAM;
    for (i = 0U; i < len; ++i) {
        uint8_t c = (uint8_t)name[i];
        if (c < 33U || c >= 127U || c == '/' || c == '\\') return Q9_ERR_BPNAM;
    }
    err = sec_read(pd->com.dev, child, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info)) return Q9_ERR_PARAM;
    err = sec_read(pd->com.dev, parent, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || !info.directory || info.size % 64U)
        return Q9_ERR_PARAM;
    if (info.size > 0xffffffffU - 64U) return Q9_ERR_FULL;
    err = os9k_dir_find(pd, parent, name, len, &found);
    if (err == Q9_ERR_OK) return Q9_ERR_CEF;
    if (err != Q9_ERR_PNNF) return err;
    for (pos = 0U; pos < info.size; pos += 64U) {
        err = os9k_read_at(pd, parent, pos, entry, sizeof(entry), &actual);
        if (err != Q9_ERR_OK || actual != sizeof(entry)) return err != Q9_ERR_OK ? err : Q9_ERR_PARAM;
        if (!entry[0]) { slot = pos; break; }
    }
    if (slot == 0xffffffffU) slot = info.size;
    zero_mem(entry, sizeof(entry));
    for (i = 0U; i < len; ++i) entry[i] = (uint8_t)name[i];
    q9_rbf_put32(os9k_format(pd), entry + 60U, child);
    err = os9k_write_at(pd, parent, slot, entry, sizeof(entry), &actual);
    if (err != Q9_ERR_OK) return err;
    return actual == sizeof(entry) ? Q9_ERR_OK : Q9_ERR_PARAM;
}

#define OS9K_FD_SMALL       0x10000U    /* FD_SMALLFILE: data inside the file descriptor */
#define OS9K_FD_DIRECTORY   0x8000U     /* FD_DIRECTORY */
#define OS9K_FD_PERMS       0x777U      /* read, write, execute/search for owner, group, world */
#define OS9K_INLINE_MAX     (Q9RBF_SEC_SIZE - 56U)
#define OS9K_FD_GROUP       14U         /* u16 fd_group */
#define OS9K_FD_OWNER       16U         /* u16 fd_owner */
#define OS9K_FD_CTIME       24U         /* u32 fd_ctime: creation, never changed */
#define OS9K_FD_ATIME       28U         /* u32 fd_atime: last access */
#define OS9K_FD_MTIME       32U         /* u32 fd_mtime: last modification */
#define OS9K_FD_UTIME       36U         /* u32 fd_utime: last change of data or descriptor */

#define OS9K_FD_REV         44U         /* u16 edition of the creating file manager */
#define OS9K_EDITION        1U

#define OS9K_EPOCH_1980     315532800U  /* seconds from 1970-01-01 to 1980-01-01 */

/* Current system time (Q$Time, seconds since 1970) in the epoch of the volume (rid_flags: 1970,
 * or 1980 on OS-9000 V1 volumes); 0 when the kernel cannot tell. */
static uint32_t os9k_now(const Q9RBFX_PathDesc *pd)
{
    uint32_t now;
    uint8_t b[Q9X_PB_MAXSIZE];
    zero_mem(b, sizeof(b));
    q9_putle16(b, Q9_PB_CODE, Q9_SVC_TIME);
    q9_putle16(b, Q9_PB_EDITION, 1U);
    q9_putle32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    if (q9rbfx_kcall(b) != Q9_ERR_OK) return 0U;
    now = q9_getle32(b, Q9X_TIME_SECONDS);
    if (!(pd->disk_format & OS9K_TIME80)) return now;
    return now > OS9K_EPOCH_1980 ? now - OS9K_EPOCH_1980 : 0U;
}

/* Set fd_mtime and fd_utime of a file or directory after a change. The descriptor is written
 * only when the second has changed, so a stream of writes costs at most one extra descriptor
 * write per second. fd_atime is not kept up to date on reads (no write per read). */
static uint32_t os9k_touch(Q9RBFX_PathDesc *pd, uint32_t fd_lsn)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t now = os9k_now(pd), err;
    if (!now) return Q9_ERR_OK;
    err = sec_read(pd->com.dev, fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    q9_rbf_volume volume = os9k_volume(pd);
    if (q9_rbf_check_descriptor(&volume, fd, sizeof(fd))) return Q9_ERR_PARAM;
    if (q9_rbf_u32(volume.format, fd + OS9K_FD_MTIME) == now &&
        q9_rbf_u32(volume.format, fd + OS9K_FD_UTIME) == now) return Q9_ERR_OK;
    q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_MTIME, now);
    q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_UTIME, now);
    return os9k_store_fd(pd, fd_lsn, fd);
}

/* Find a directory entry by name and return its child FD and byte position in the directory. */
static uint32_t os9k_dir_locate(Q9RBFX_PathDesc *pd, uint32_t dir, const char *name,
                                uint32_t len, uint32_t *child, uint32_t *where)
{
    uint8_t fd[Q9RBF_SEC_SIZE], entry[64];
    char decoded[45];
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint32_t pos, actual, fdlsn, err, i;
    err = sec_read(pd->com.dev, dir, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || !info.directory || info.size % 64U)
        return Q9_ERR_PARAM;
    for (pos = 0U; pos < info.size; pos += 64U) {
        err = os9k_read_at(pd, dir, pos, entry, sizeof(entry), &actual);
        if (err != Q9_ERR_OK || actual != sizeof(entry)) return err != Q9_ERR_OK ? err : Q9_ERR_PARAM;
        if (q9_rbf_decode_dirent(&volume, entry, sizeof(entry), decoded, sizeof(decoded), &fdlsn))
            return Q9_ERR_PARAM;
        if (!decoded[0]) continue;
        for (i = 0U; i < len && decoded[i] && to_lower(decoded[i]) == to_lower(name[i]); ++i) {}
        if (i == len && decoded[i] == 0) { *child = fdlsn; *where = pos; return Q9_ERR_OK; }
    }
    return Q9_ERR_PNNF;
}

/* Add delta to the link count of a file descriptor. */
static uint32_t os9k_links(Q9RBFX_PathDesc *pd, uint32_t fd_lsn, int delta)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t links, err = sec_read(pd->com.dev, fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    q9_rbf_volume volume = os9k_volume(pd);
    if (q9_rbf_check_descriptor(&volume, fd, sizeof(fd))) return Q9_ERR_PARAM;
    links = q9_rbf_u16(volume.format, fd + 18U);
    if (delta > 0 && links == 0xffffU) return Q9_ERR_PARAM;
    if (delta < 0 && links == 0U) return Q9_ERR_PARAM;
    q9_rbf_put16(os9k_format(pd), fd + 18U, (uint16_t)(links + (uint32_t)delta));
    return os9k_store_fd(pd, fd_lsn, fd);
}

/* Allocate and write the file descriptor of a new, empty small file or directory. A directory
 * starts with its ".." and "." entries inside the descriptor. Group and owner come from the
 * process that creates it, all time stamps are the current time. */
static uint32_t os9k_new_fd(Q9RBFX_PathDesc *pd, int is_dir, uint32_t parent, uint32_t *out)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t lsn, err = os9k_alloc(pd, &lsn);
    if (err != Q9_ERR_OK) return err;
    zero_mem(fd, sizeof(fd));
    q9_rbf_put32(os9k_format(pd), fd, 0xfdb0b0fdU);
    q9_rbf_put32(os9k_format(pd), fd + 8U, OS9K_FD_SMALL | OS9K_FD_PERMS | (is_dir ? OS9K_FD_DIRECTORY : 0U));
    q9_rbf_put16(os9k_format(pd), fd + 18U, is_dir ? 2U : 1U);
    q9_rbf_put16(os9k_format(pd), fd + OS9K_FD_REV, OS9K_EDITION);
    q9_rbf_put16(os9k_format(pd), fd + OS9K_FD_GROUP, pd->com.owner.gu.group);
    q9_rbf_put16(os9k_format(pd), fd + OS9K_FD_OWNER, pd->com.owner.gu.user);
    {
        uint32_t now = os9k_now(pd);
        q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_CTIME, now);
        q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_ATIME, now);
        q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_MTIME, now);
        q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_UTIME, now);
    }
    if (is_dir) {
        fd[48U] = '.'; fd[49U] = '.';
        q9_rbf_put32(os9k_format(pd), fd + 48U + 60U, parent);
        fd[112U] = '.';
        q9_rbf_put32(os9k_format(pd), fd + 112U + 60U, lsn);
        q9_rbf_put32(os9k_format(pd), fd + 20U, 128U);
    }
    q9_rbf_put32(os9k_format(pd), fd + Q9RBF_SEC_SIZE - 8U, lsn);       /* link_prev: only descriptor block */
    q9_rbf_put32(os9k_format(pd), fd + Q9RBF_SEC_SIZE - 4U, lsn);       /* link_next */
    err = os9k_store_fd(pd, lsn, fd);
    if (err != Q9_ERR_OK) {
        (void)os9k_bitmap_change(pd, lsn, 0);
        return err;
    }
    *out = lsn;
    return Q9_ERR_OK;
}

/* Check the complete chain before unlinking, then walk it again to release blocks. */
static uint32_t os9k_file_blocks(Q9RBFX_PathDesc *pd, uint32_t fd_lsn, int release)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE];
    uint32_t current = fd_lsn, chain = 0U, err, i, k;
    err = sec_read(pd->com.dev, current, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info)) return Q9_ERR_PARAM;
    for (;;) {
        if (!info.inline_data) {
            for (i = 0U; i < OS9K_SEGMENTS; ++i) {
                uint32_t start, count;
                if (q9_rbf_decode_segment(&volume, fd, sizeof(fd), i, &start, &count)) return Q9_ERR_PARAM;
                if (!count) break;
                if (!release) continue;
                for (k = 0U; k < count; ++k) {
                    err = os9k_bitmap_change(pd, start + k, 0);
                    if (err != Q9_ERR_OK) return err;
                }
            }
        } else if (q9_rbf_u32(volume.format, fd + OS9K_LINK_NEXT) != fd_lsn) return Q9_ERR_PARAM;
        if (release) {
            err = os9k_bitmap_change(pd, current, 0);
            if (err != Q9_ERR_OK) return err;
        }
        if (++chain > volume.blocks) return Q9_ERR_PARAM;
        err = os9k_next_fd(pd, fd_lsn, &current, fd);
        if (err == Q9_ERR_EOF) return Q9_ERR_OK;
        if (err != Q9_ERR_OK) return err;
    }
}

/* Create a file or directory leaf in parent. */
static uint32_t os9k_create(Q9RBFX_PathDesc *pd, uint32_t parent, const char *leaf,
                            uint32_t len, int is_dir, uint32_t *out)
{
    uint32_t child, where, lsn, err;
    err = os9k_dir_locate(pd, parent, leaf, len, &child, &where);
    if (err == Q9_ERR_OK) return Q9_ERR_CEF;
    if (err != Q9_ERR_PNNF) return err;
    err = os9k_new_fd(pd, is_dir, parent, &lsn);
    if (err != Q9_ERR_OK) return err;
    err = os9k_dir_insert(pd, parent, leaf, len, lsn);
    if (err != Q9_ERR_OK) {
        (void)os9k_bitmap_change(pd, lsn, 0);
        return err;
    }
    if (is_dir) {
        err = os9k_links(pd, parent, 1);       /* ".." of the new directory */
        if (err != Q9_ERR_OK) return err;
    }
    (void)os9k_touch(pd, parent);              /* entry is in place: time stamp is secondary */
    *out = lsn;
    return Q9_ERR_OK;
}

/* Delete leaf of parent: remove the entry; when the last link goes, free the file. A directory
 * must be empty (only "." and ".."). */
static uint32_t os9k_delete(Q9RBFX_PathDesc *pd, uint32_t parent, const char *leaf, uint32_t len)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE], entry[64];
    char decoded[45];
    uint32_t child, where, pos, actual, fdlsn, err;
    err = os9k_dir_locate(pd, parent, leaf, len, &child, &where);
    if (err != Q9_ERR_OK) return err;
    err = sec_read(pd->com.dev, child, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info)) return Q9_ERR_PARAM;
    if (info.directory) {
        for (pos = 0U; pos < info.size; pos += 64U) {
            err = os9k_read_at(pd, child, pos, entry, sizeof(entry), &actual);
            if (err != Q9_ERR_OK || actual != sizeof(entry)) return err != Q9_ERR_OK ? err : Q9_ERR_PARAM;
            if (q9_rbf_decode_dirent(&volume, entry, sizeof(entry), decoded, sizeof(decoded), &fdlsn))
                return Q9_ERR_PARAM;
            if (decoded[0] && !(decoded[0] == '.' && (!decoded[1] || (decoded[1] == '.' && !decoded[2]))))
                return Q9_ERR_DNE;
        }
    }
    if (info.directory || info.links <= 1U) {
        err = os9k_file_blocks(pd, child, 0);
        if (err != Q9_ERR_OK) return err;
    }
    zero_mem(entry, sizeof(entry));
    err = os9k_write_at(pd, parent, where, entry, sizeof(entry), &actual);
    if (err != Q9_ERR_OK) return err;
    (void)os9k_touch(pd, parent);
    if (info.directory) {
        (void)os9k_links(pd, parent, -1);
        return os9k_file_blocks(pd, child, 1);
    }
    if (info.links > 1U) return os9k_links(pd, child, -1);   /* other hard links remain */
    return os9k_file_blocks(pd, child, 1);
}

/* SS_Size on an open file. Shrinking only sets the size, as on classic volumes: the blocks stay
 * with the file, later writes reuse them and delete frees them. Growing appends zero bytes. */
static uint32_t os9k_set_size(Q9RBFX_PathDesc *pd, uint32_t size)
{
    q9_rbf_volume volume = os9k_volume(pd);
    q9_rbf_fd info;
    uint8_t fd[Q9RBF_SEC_SIZE], zero[Q9RBF_SEC_SIZE];
    uint32_t err, i, actual;
    if (pd->is_dir) return Q9_ERR_PARAM;
    if (!(pd->com.mode & MODE_WRITE)) return Q9_ERR_BMODE;
    err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    if (q9_rbf_decode_fd(&volume, fd, sizeof(fd), &info) || info.directory) return Q9_ERR_PARAM;
    if (size <= info.size) {
        if (size == info.size) return Q9_ERR_OK;
        if (info.inline_data)                           /* no stale bytes in the descriptor */
            for (i = 48U + size; i < 48U + info.size; ++i) fd[i] = 0U;
        q9_rbf_put32(os9k_format(pd), fd + 20U, size);
        err = os9k_store_fd(pd, pd->fd_lsn, fd);
        if (err != Q9_ERR_OK) return err;
        pd->file_size = size;
        return os9k_touch(pd, pd->fd_lsn);
    }
    zero_mem(zero, sizeof(zero));
    while (info.size < size) {
        uint32_t n = size - info.size;
        if (n > sizeof(zero)) n = sizeof(zero);
        err = os9k_write_at(pd, pd->fd_lsn, info.size, zero, n, &actual);
        info.size += actual;
        pd->file_size = info.size;
        if (err != Q9_ERR_OK) return err;
    }
    return os9k_touch(pd, pd->fd_lsn);
}

/* SS_Rename on an open directory: names holds the old and the new leaf name, 64 bytes each.
 * The entry keeps its place and its file descriptor; only the name changes. */
static uint32_t os9k_rename(Q9RBFX_PathDesc *pd, const uint8_t *names)
{
    uint8_t entry[64];
    uint32_t len[2], which, i, child, where, other, other_where, actual, err;
    if (!names || !pd->is_dir || !(pd->com.mode & MODE_WRITE)) return Q9_ERR_BMODE;
    for (which = 0U; which < 2U; ++which) {
        const uint8_t *name = names + which * 64U;
        for (i = 0U; i <= Q9RBF_OS9K_NAME_MAX && name[i] != 0U; ++i)
            if (name[i] < 33U || name[i] >= 127U || name[i] == '/' || name[i] == '\\')
                return Q9_ERR_BPNAM;
        if (i == 0U || i > Q9RBF_OS9K_NAME_MAX || (name[0] == '.' && (i == 1U || (i == 2U && name[1] == '.'))))
            return Q9_ERR_BPNAM;
        len[which] = i;
    }
    err = os9k_dir_locate(pd, pd->fd_lsn, (const char *)names, len[0], &child, &where);
    if (err != Q9_ERR_OK) return err;
    err = os9k_dir_locate(pd, pd->fd_lsn, (const char *)names + 64U, len[1], &other, &other_where);
    if (err == Q9_ERR_OK && other_where != where) return Q9_ERR_CEF;    /* only a change of case */
    if (err != Q9_ERR_OK && err != Q9_ERR_PNNF) return err;
    zero_mem(entry, sizeof(entry));
    for (i = 0U; i < len[1]; ++i) entry[i] = names[64U + i];
    q9_rbf_put32(os9k_format(pd), entry + 60U, child);
    err = os9k_write_at(pd, pd->fd_lsn, where, entry, sizeof(entry), &actual);
    if (err != Q9_ERR_OK) return err;
    if (actual != sizeof(entry)) return Q9_ERR_PARAM;
    return os9k_touch(pd, pd->fd_lsn);
}

/* SetStat codes on OS-9000 volumes; others are not supported yet. */
static uint32_t os9k_setstat(Q9RBFX_PathDesc *pd, uint32_t code, const uint8_t *param)
{
    if (code == SS_SIZE)
        return param ? os9k_set_size(pd, q9_getle32(param, 0U)) : Q9_ERR_PARAM;
    if (code == SS_RENAME)
        return os9k_rename(pd, param);
    return Q9_ERR_UNKSVC;
}
#endif
