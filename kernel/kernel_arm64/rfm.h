/* RFM backend interface used by native ARM64 IOMan. */
#ifndef Q9A_RFM_H
#define Q9A_RFM_H
#include <stdint.h>
#include <stddef.h>
#include "dwio.h"
#include "fiber.h"
#define Q9A_RFM_ABI 11U
#define Q9A_RFM_STATE_SIZE 24576U
enum q9a_remote_operation { Q9R_OPEN,Q9R_CLOSE,Q9R_READ,Q9R_READLN,Q9R_WRITE,Q9R_WRITLN,
    Q9R_CLOSE_MASK,Q9R_SEEK,Q9R_STATUS,Q9R_INFO,Q9R_DESCRIPTOR,Q9R_REMOVE,Q9R_MKDIR,Q9R_SETSTAT };
struct q9a_rfm_job {
    struct q9a_rfm_job *next;
    uint64_t token;
    uint32_t operation,path,mode,count,argument,permissions,initial_size,value;
    int result; unsigned int done;
    /* Optional pathname and payload follow the job in the same allocation. */
    char *name;size_t name_size;
    unsigned char *data;size_t data_size;
};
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
    void (*submit)(void *,struct q9a_rfm_job *);
    void (*cancel)(void *,struct q9a_rfm_job *);
    void (*poll)(void *);
    int (*interrupt)(void *,uint32_t);
};
struct q9a_rfm_config {
    char device[33],root[33];
    q9a_fiber_switch switch_fiber;
    uint64_t (*counter)(void);
};
typedef int (*q9a_rfm_init)(void *, size_t, const struct q9a_dwio_ops *, const struct q9a_rfm_config *, struct q9a_rfm_ops *);
#endif
