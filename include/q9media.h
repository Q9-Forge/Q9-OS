#ifndef Q9_MEDIA_H
#define Q9_MEDIA_H
#include <stdint.h>
#define Q9_SS_FORMAT_Q9 0x5142U
#define Q9_SS_VOLUME_ID 0x5143U
struct q9_volume_id {
    uint8_t guid[16]; /* on-disk GPT byte order */
};
#define Q9_SS_MEDIA 0x5140U
#define Q9_SS_SECTOR 0x5141U
struct q9_media {
    uint64_t sectors;
    uint32_t sector_size;
    char model[41];
    uint8_t reserved[3];
};
struct q9_sector {
    uint64_t lba;
    uint8_t data[4096];
};
#endif
