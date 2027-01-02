#ifndef Q9A_DWIO_H
#define Q9A_DWIO_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_DWIO_ABI 4U
/* Descriptor mode flag supplied by callers with room for the stop callback. */
#define Q9A_DWIO_WANT_STOP (1U<<31)
#define Q9A_DWIO_STATE_SIZE 16384U
struct q9a_device_config;
struct q9a_dwio_ops {
    uint32_t abi;
    void *state;
    int (*begin)(void *);
    int (*write)(void *, const void *, unsigned int);
    int (*read)(void *, void *, unsigned int);
    void (*abort)(void *);
    void (*set_wait)(void *,int (*)(void *,uint64_t),void *);
    int (*interrupt)(void *,uint32_t);
    /* DHF register command, used by the DHF manager. */
    uint32_t dhf_version;
    int (*dhf_command)(void *, unsigned char [40]);
    /* One synchronous submission; driver-owned copies remain safe on timeout. */
    int (*writev)(void *, const void *, unsigned int, const void *, unsigned int);
    /* Optional for older drivers. Quiesce all queue accesses before freeing state. */
    int (*stop)(void *);
};
typedef int (*q9a_dwio_init)(void *, size_t, const struct q9a_device_config *, struct q9a_dwio_ops *);
#endif
