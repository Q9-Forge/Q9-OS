/* Decode classic OS-9 and little-endian OS-9000 on-disk structures. */
#include "rbf_format.h"

static uint32_t be16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t be24(const uint8_t *p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }
static uint32_t be32(const uint8_t *p) { return (be16(p) << 16) | be16(p + 2); }
static uint32_t le16(const uint8_t *p) { return p[0] | ((uint32_t)p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p + 2) << 16); }
static int valid_size(uint32_t size) { return size >= 256 && size <= 4096 && (size & (size - 1)) == 0; }

int q9_rbf_decode_volume(const uint8_t *block, size_t length, uint16_t classic_size,
                         q9_rbf_volume *volume)
{
    uint32_t size;
    if (!block || !volume || length < 106) return -1;
    volume->format = Q9_RBF_INVALID;
    volume->bitmap_fd = 0;
    if (le32(block) == 0xadb0b0adU) {
        if (block[88] != 'L') return -1;
        size = le16(block + 20);
        volume->blocks = le32(block + 8);
        volume->root_fd = le32(block + 40);
        volume->bitmap_fd = le32(block + 28);
        if (!valid_size(size) || volume->blocks < 5 || volume->root_fd == 0 ||
            volume->root_fd >= volume->blocks || volume->bitmap_fd == 0 ||
            volume->bitmap_fd >= volume->blocks) return -1;
        volume->format = Q9_RBF_OS9000_LE;
    } else {
        size = classic_size ? classic_size : be16(block + 104);
        if (!size) size = 256;
        volume->blocks = be24(block);
        volume->root_fd = be24(block + 8);
        if (!valid_size(size) || volume->blocks < 5 || !volume->root_fd ||
            volume->root_fd >= volume->blocks || !be16(block + 4) || !be16(block + 6)) return -1;
        volume->format = Q9_RBF_CLASSIC;
    }
    volume->block_size = (uint16_t)size;
    return 0;
}

int q9_rbf_decode_fd(const q9_rbf_volume *volume, const uint8_t *block, size_t length,
                     q9_rbf_fd *fd)
{
    if (!volume || !block || !fd || length < volume->block_size) return -1;
    if (volume->format == Q9_RBF_CLASSIC) {
        fd->flags = block[0];
        fd->size = be32(block + 9);
        fd->links = block[8];
        fd->directory = (block[0] & 0x80) != 0;
        fd->inline_data = 0;
    } else if (volume->format == Q9_RBF_OS9000_LE) {
        uint32_t parity = 0;
        size_t i;
        if (le32(block) != 0xfdb0b0fdU) return -1;
        for (i = 0; i < volume->block_size; i += 4) parity ^= le32(block + i);
        if (parity != 0xffffffffU) return -1;
        fd->flags = le32(block + 8);
        fd->size = le32(block + 20);
        fd->links = le16(block + 18);
        fd->directory = (fd->flags & 0x8000U) != 0;
        fd->inline_data = (fd->flags & 0x10000U) != 0;
        if (fd->inline_data && fd->size > volume->block_size - 56U) return -1;
    } else return -1;
    return 0;
}

int q9_rbf_decode_segment(const q9_rbf_volume *volume, const uint8_t *block, size_t length,
                          uint32_t index, uint32_t *start, uint32_t *count)
{
    size_t off, width, end;
    if (!volume || !block || !start || !count || length < volume->block_size) return -1;
    if (volume->format == Q9_RBF_CLASSIC) { off = 16; width = 5; end = volume->block_size; }
    else if (volume->format == Q9_RBF_OS9000_LE) { off = 48; width = 8; end = volume->block_size - 8; }
    else return -1;
    if (index >= (end - off) / width) return -1;
    off += index * width;
    if (volume->format == Q9_RBF_CLASSIC) { *start = be24(block + off); *count = be16(block + off + 3); }
    else { *start = le32(block + off); *count = le32(block + off + 4); }
    if (*count && (!*start || *start >= volume->blocks || *count > volume->blocks - *start)) return -1;
    return 0;
}

int q9_rbf_decode_dirent(const q9_rbf_volume *volume, const uint8_t *entry, size_t length,
                         char *name, size_t capacity, uint32_t *fd_block)
{
    size_t i, limit;
    if (!volume || !entry || !name || !fd_block || capacity == 0) return -1;
    if (volume->format == Q9_RBF_CLASSIC) { if (length < 32) return -1; limit = 28; *fd_block = be24(entry + 29); }
    else if (volume->format == Q9_RBF_OS9000_LE) { if (length < 64) return -1; limit = 44; *fd_block = le32(entry + 60); }
    else return -1;
    if (!entry[0]) { name[0] = 0; *fd_block = 0; return 0; }
    for (i = 0; i < limit; ++i) {
        uint8_t c = entry[i];
        if (volume->format == Q9_RBF_OS9000_LE && !c) break;
        if (i + 1 >= capacity) return -1;
        name[i] = (char)(volume->format == Q9_RBF_CLASSIC ? c & 0x7f : c);
        if (volume->format == Q9_RBF_CLASSIC && (c & 0x80)) { ++i; break; }
    }
    if (i == limit && (volume->format == Q9_RBF_OS9000_LE || !(entry[i - 1] & 0x80))) return -1;
    if (!*fd_block || *fd_block >= volume->blocks) return -1;
    name[i] = 0;
    return 0;
}
