#ifndef Q9_PI_UPDATE_FORMAT_H
#define Q9_PI_UPDATE_FORMAT_H
#include <stddef.h>
#include <stdint.h>
#define Q9_UPDATE_BOARD 400U
#define Q9_UPDATE_FIRST 0xd5034fdfU
#define Q9_UPDATE_LIMIT 0x100000U
#define Q9_UPDATE_DEST 0x80000U
#define Q9_UPDATE_STAGE 0x800000U
#define Q9_UPDATE_DTB 0xe00000U
#define Q9_UPDATE_JUMP 0xf00000U
#include "../../../../../driver/system/bcm/ram_update.h"
#endif
