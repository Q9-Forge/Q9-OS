/* IOMan native request and dependency interfaces. */
#ifndef Q9A_IO_H
#define Q9A_IO_H
#include "../../include/q9scf_native.h"
#include "rfm.h"
/* Remote drives (RFM/DHF descriptors) IOMan can attach at the same time; the kernel provides
   one manager and one transport state block per drive. */
#define Q9A_REMOTE_DEVICES 8U
struct q9a_module_view { const uint8_t *image; size_t size; uint32_t entry, name; };
struct q9a_io_dependencies {
    /* System arena callbacks: allocate returns zeroed storage, release uses requested size. */
    void *(*allocate)(size_t);
    void (*release)(void *, size_t);
    q9a_fiber_switch switch_fiber;
    uint64_t (*counter)(void);
    uint32_t path_limit;
    void *module_context;
    int (*link_module)(void *, const char *, unsigned int, struct q9a_module_view *);
    void (*unlink_module)(void *, const struct q9a_module_view *);
    void *driver_state;
    size_t driver_size;
    void *console_state;
    struct q9a_file_ops console;
    /* remote_count blocks of remote_size (manager) and transport_size (driver) bytes each,
       one pair per remote drive; 0 counts as one block. */
    void *remote_state;
    size_t remote_size;
    void *transport_state;
    size_t transport_size;
    uint32_t remote_count;
    /* Generic private-state module instantiation; IOMan owns device policy. */
    int (*instantiate)(void *,const struct q9a_module_view *,uint64_t,struct q9a_native_allocation *);
    struct q9a_driver_services services;
    const void *boot_context;
    const char *system_device;
    int (*send_signal)(uint32_t,uint32_t);
    const char *(*program)(uint32_t);
    /* Owner (group.user) of a process, so managers can enforce privileged codes. */
    uint32_t (*owner)(uint32_t);
    /* Register a resident descriptor with one link owned by the attachment. */
    int (*create_descriptor)(void *,const struct q9a_module_view *,
                             const struct q9a_instance_request *,struct q9a_module_view *);
    /* System time in seconds since 1970 for file time stamps, 0 while the clock is not set. */
    uint32_t (*seconds)(void);
};
struct q9a_io_request {
    uint32_t service, pid;
    uint64_t path, buffer, count, argument, token;
};
struct q9a_io_ops {
    uint32_t abi;
    int (*fork)(void *, uint32_t, uint32_t, const char *, uint32_t);
    void (*exit)(void *, uint32_t);
    void (*cancel)(void *, uint32_t);
    int64_t (*dispatch)(void *, const struct q9a_io_request *);
    void (*poll)(void *);
    int (*ready)(void *,uint32_t,uint64_t);
    int (*interrupt)(void *,uint32_t);
    void (*abandon)(void *,uint32_t,uint32_t);
    void (*diagnostic)(void *,unsigned char);
    int (*control)(void *,uint32_t);
};
typedef int (*q9a_io_init)(void *, size_t, const struct q9a_io_dependencies *, struct q9a_io_ops *);
#endif
