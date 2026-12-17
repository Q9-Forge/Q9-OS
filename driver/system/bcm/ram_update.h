/* Q9PIUPD1. Each board supplies its ID, first instruction, load address
 * and staging limit. A rejected transfer never authorizes a handoff. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define Q9_UPDATE_HEADER 32U
static inline uint32_t update_le32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
#include "../../../include/q9crc32.h"
static inline uint32_t q9_update_crc(const unsigned char *p, size_t size)
{
    return q9_crc32(p,size);
}
static inline int q9_update_header(const unsigned char *p, uint32_t *size, uint32_t *crc)
{
    const char magic[] = "Q9PIUPD1";
    for (unsigned i = 0; i < 8; i++)
        if (p[i] != (unsigned char)magic[i])
            return 0;
    if (update_le32(p + 8) != 1 || update_le32(p + 12) != Q9_UPDATE_BOARD ||
        update_le32(p + 24) != Q9_UPDATE_DEST || update_le32(p + 28) != Q9_UPDATE_DEST)
        return 0;
    *size = update_le32(p + 16);
    *crc = update_le32(p + 20);
    return *size >= 64 && *size <= Q9_UPDATE_LIMIT;
}
static inline int q9_update_image(const unsigned char *p, size_t size, uint32_t crc)
{
    return size >= 64 && size <= Q9_UPDATE_LIMIT && update_le32(p) == Q9_UPDATE_FIRST &&
           q9_update_crc(p, size) == crc;
}

static inline int q9_update_blocks(unsigned char *stage, unsigned size, int (*send)(const char *),
                                   int (*receive)(unsigned char *, unsigned))
{
    if (!send("Q9UPDATE SEND\n"))
        return 0;
    for (unsigned at = 0; at < size;) {
        unsigned n = size - at;
        if (n > 4096)
            n = 4096;
        if (!receive(stage + at, n))
            return 0;
        at += n;
        if (!send("Q9UPDATE NEXT\n"))
            return 0;
    }
    return 1;
}

static inline uint32_t q9_update_receive(unsigned char *stage, int (*send)(const char *),
                                         int (*receive)(unsigned char *, unsigned))
{
    unsigned char header[Q9_UPDATE_HEADER], commit[5];
    uint32_t size, crc;
    if (!receive(header, sizeof(header)) || !q9_update_header(header, &size, &crc))
        return 0;
    if (!q9_update_blocks(stage,size,send,receive))
        return 0;
    if (!q9_update_image(stage, size, crc))
        return 0;
    if (!send("Q9UPDATE VERIFIED\n") || !receive(commit, 5) || commit[0] != 'B' ||
        commit[1] != 'O' || commit[2] != 'O' || commit[3] != 'T' || commit[4] != '\n')
        return 0;
    return size;
}
