/* SDHCI transport. All addresses are 512-byte logical sectors. */
#ifndef Q9_SDHOST_H
#define Q9_SDHOST_H
#include <stdint.h>
struct q9_sd_io {
    void *context;
    uint32_t (*read)(void *,unsigned);
    void (*write)(void *,unsigned,uint32_t);
    uint32_t (*millis)(void *);
};
struct q9_sd {
    struct q9_sd_io io;
    uint64_t sectors;
    uint32_t base_clock,clock,rca,ocr,last_command,last_irq,last_response;
    int ready,error;
};
enum { Q9_SD_TIMEOUT=-1,Q9_SD_CONTROLLER=-2,Q9_SD_RESPONSE=-3,
       Q9_SD_UNSUPPORTED=-4,Q9_SD_RANGE=-5 };
int q9_sd_init(struct q9_sd *,const struct q9_sd_io *,uint32_t);
int q9_sd_read(struct q9_sd *,uint64_t,void *);
int q9_sd_write(struct q9_sd *,uint64_t,const void *);
int q9_sd_sync(struct q9_sd *);
#endif
