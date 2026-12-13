/* On-disk RBF decoding shared by file-manager ports. */
#ifndef Q9_RBF_FORMAT_H
#define Q9_RBF_FORMAT_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
    Q9_RBF_INVALID = 0,
    Q9_RBF_CLASSIC = 1,
    Q9_RBF_OS9000_LE = 2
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

/* Zero denotes success. The caller must provide complete blocks. */
int q9_rbf_decode_volume(const uint8_t *block, size_t length, uint16_t classic_size,
                         q9_rbf_volume *volume);
int q9_rbf_decode_fd(const q9_rbf_volume *volume, const uint8_t *block, size_t length,
                     q9_rbf_fd *fd);
int q9_rbf_decode_segment(const q9_rbf_volume *volume, const uint8_t *block, size_t length,
                          uint32_t index, uint32_t *start, uint32_t *count);
int q9_rbf_decode_dirent(const q9_rbf_volume *volume, const uint8_t *entry, size_t length,
                         char *name, size_t capacity, uint32_t *fd_block);

#endif
