/* On-disk RBF decoding shared by file-manager ports. */
#ifndef Q9_RBF_FORMAT_H
#define Q9_RBF_FORMAT_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
    Q9_RBF_INVALID = 0,
    Q9_RBF_CLASSIC = 1,
    Q9_RBF_OS9000_LE = 2,
    Q9_RBF_OS9000_BE = 3
} q9_rbf_format;

typedef struct {
    q9_rbf_format format;
    uint32_t blocks;
    uint32_t root_fd;
    uint32_t bitmap_fd;
    uint16_t block_size;
} q9_rbf_volume;

typedef struct {
    uint32_t size;
    uint32_t flags;
    uint32_t links;
    int directory;
    int inline_data;
} q9_rbf_fd;

/* Only numeric disk fields use the volume's byte order. Kernel parameter
 * blocks, file bytes, names and the MSB-first bitmap are independent of it. */
static inline int q9_rbf_os9000(q9_rbf_format f)
{
    return f == Q9_RBF_OS9000_LE || f == Q9_RBF_OS9000_BE;
}

static inline uint16_t q9_rbf_u16(q9_rbf_format f, const uint8_t *p)
{
    return f == Q9_RBF_OS9000_BE ? (uint16_t)((p[0] << 8) | p[1])
                                 : (uint16_t)((p[1] << 8) | p[0]);
}

static inline uint32_t q9_rbf_u32(q9_rbf_format f, const uint8_t *p)
{
    uint32_t a = q9_rbf_u16(f, p), b = q9_rbf_u16(f, p + 2);
    return f == Q9_RBF_OS9000_BE ? (a << 16) | b : (b << 16) | a;
}

static inline void q9_rbf_put16(q9_rbf_format f, uint8_t *p, uint16_t v)
{
    unsigned hi = f == Q9_RBF_OS9000_BE ? 0 : 1;
    p[hi] = (uint8_t)(v >> 8);
    p[1 - hi] = (uint8_t)v;
}

static inline void q9_rbf_put32(q9_rbf_format f, uint8_t *p, uint32_t v)
{
    unsigned hi = f == Q9_RBF_OS9000_BE ? 0 : 2;
    q9_rbf_put16(f, p + hi, (uint16_t)(v >> 16));
    q9_rbf_put16(f, p + 2 - hi, (uint16_t)v);
}

/* Zero denotes success. The caller must provide complete blocks. */
int q9_rbf_decode_volume(const uint8_t *block, size_t length, uint16_t classic_size,
                         q9_rbf_volume *volume);
/* Continuation blocks have parity and links but no valid fd_stats payload. */
int q9_rbf_check_descriptor(const q9_rbf_volume *volume, const uint8_t *block, size_t length);
int q9_rbf_decode_fd(const q9_rbf_volume *volume, const uint8_t *block, size_t length,
                     q9_rbf_fd *fd);
int q9_rbf_decode_segment(const q9_rbf_volume *volume, const uint8_t *block, size_t length,
                          uint32_t index, uint32_t *start, uint32_t *count);
int q9_rbf_decode_dirent(const q9_rbf_volume *volume, const uint8_t *entry, size_t length,
                         char *name, size_t capacity, uint32_t *fd_block);

#endif
