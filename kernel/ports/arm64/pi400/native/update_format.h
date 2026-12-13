#ifndef Q9_PI_UPDATE_FORMAT_H
#define Q9_PI_UPDATE_FORMAT_H
#include <stddef.h>
#include <stdint.h>
#define Q9_UPDATE_HEADER 32U
#define Q9_UPDATE_LIMIT 0x100000U
#define Q9_UPDATE_DEST 0x80000U
#define Q9_UPDATE_STAGE 0x800000U
#define Q9_UPDATE_DTB 0xe00000U
#define Q9_UPDATE_JUMP 0xf00000U
uint32_t q9_update_crc(const unsigned char *,size_t);
int q9_update_header(const unsigned char *,uint32_t *,uint32_t *);
int q9_update_image(const unsigned char *,size_t,uint32_t);
#endif
