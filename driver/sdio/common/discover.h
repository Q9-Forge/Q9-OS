#ifndef Q9_SDIO_DISCOVER_H
#define Q9_SDIO_DISCOVER_H
#include <stdint.h>
#include "../../block/sd/common/sdhost.h"
struct q9_sdio_id {
    uint16_t vendor, device;
    uint8_t functions, revision;
};
/* One-bit SDHCI identification only. No function enable or data writes. */
int q9_sdio_discover(struct q9_sd *, const struct q9_sd_io *, uint32_t,
                     struct q9_sdio_id *);
int q9_sdio_read8(struct q9_sd *,unsigned fn,uint32_t address,uint8_t *);
int q9_sdio_write8(struct q9_sd *,unsigned fn,uint32_t address,uint8_t);
/* Incrementing byte mode, 4..512 bytes in multiples of four. */
int q9_sdio_read(struct q9_sd *,unsigned fn,uint32_t address,uint8_t *,unsigned);
int q9_sdio_write(struct q9_sd *,unsigned fn,uint32_t address,const uint8_t *,unsigned);
/* Fixed-address CMD53 transfers to a device FIFO. */
int q9_sdio_fifo_read(struct q9_sd *,unsigned,uint32_t,uint8_t *,unsigned);
int q9_sdio_fifo_write(struct q9_sd *,unsigned,uint32_t,const uint8_t *,unsigned);
int q9_sdio_read32(struct q9_sd *,unsigned fn,uint32_t address,uint32_t *);
int q9_sdio_default_speed(struct q9_sd *);
int q9_sdio_enable(struct q9_sd *,unsigned fn);
#endif
