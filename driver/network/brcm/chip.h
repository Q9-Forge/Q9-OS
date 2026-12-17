#pragma once
#include "../../sdio/common/discover.h"
#define BRCM_SDIO_VENDOR 0x02d0
#define BRCM_SDIO_4345 0x4345
#define BRCM_SDIO_43455 0xa9bf
#define BRCM_SDIO_43430 0xa9a6
int q9_brcm_chip(struct q9_sd *,const struct q9_sdio_id *,uint32_t *);
