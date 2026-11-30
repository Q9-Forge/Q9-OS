/* RFM backend interface used by native ARM64 IOMan. */
#ifndef Q9A_RFM_H
#define Q9A_RFM_H
#include <stdint.h>
#include <stddef.h>
#include "dwio.h"
#define Q9A_RFM_ABI 8U
#define Q9A_RFM_STATE_SIZE 1024U
struct q9a_rfm_ops {
    uint32_t abi;
    int (*open)(void *, unsigned int, const char *, unsigned int, uint32_t, uint32_t);
    int (*mkdir)(void *, const char *, uint32_t);
    int (*setstat)(void *, unsigned int, unsigned int, uint32_t);
    int (*read)(void *, unsigned int, void *, unsigned int);
    int (*readln)(void *, unsigned int, void *, unsigned int);
    int (*seek)(void *, unsigned int, uint32_t);
    int (*status)(void *, unsigned int, unsigned int, uint32_t *);
    int (*info)(void *, unsigned int, uint32_t, void *);
    int (*write)(void *, unsigned int, const void *, unsigned int, int);
    int (*remove)(void *, const char *, unsigned int);
    int (*descriptor)(void *, unsigned int, void *, unsigned int);
    int (*close)(void *, unsigned int);
};
struct q9a_rfm_config { char device[33], root[33]; };
typedef int (*q9a_rfm_init)(void *, size_t, const struct q9a_dwio_ops *, const struct q9a_rfm_config *, struct q9a_rfm_ops *);
#endif
