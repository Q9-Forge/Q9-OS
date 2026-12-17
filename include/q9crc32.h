#pragma once
#include <stdint.h>
#include <stddef.h>
static inline uint32_t q9_crc32_update(uint32_t crc,const unsigned char *p, size_t size)
{
    while (size--) {
        crc ^= *p++;
        for (unsigned i = 0; i < 8; i++)
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1)));
    }
    return crc;
}
static inline uint32_t q9_crc32(const unsigned char *p, size_t size)
{
    return ~q9_crc32_update(~0U,p,size);
}
