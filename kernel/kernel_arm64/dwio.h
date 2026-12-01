#ifndef Q9A_DWIO_H
#define Q9A_DWIO_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_DWIO_ABI 2U
#define Q9A_DWIO_STATE_SIZE 16384U
struct q9a_device_config;
struct q9a_dwio_ops {
    uint32_t abi;
    void *state;
    int (*begin)(void *);
    int (*write)(void *, const void *, unsigned int);
    int (*read)(void *, void *, unsigned int);
    void (*abort)(void *);
    /* One synchronous submission; driver-owned copies remain safe on timeout. */
    int (*writev)(void *, const void *, unsigned int, const void *, unsigned int);
};
typedef int (*q9a_dwio_init)(void *, size_t, const struct q9a_device_config *, struct q9a_dwio_ops *);
#endif
