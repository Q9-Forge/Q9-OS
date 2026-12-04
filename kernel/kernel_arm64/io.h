/* Native ARM64 IOMan/module interfaces. EL1 pointers never cross into headers. */
#ifndef Q9A_IO_H
#define Q9A_IO_H
#include <stdint.h>
#include <stddef.h>
#include "scf_options.h"
#include "rfm.h"
#define Q9A_IO_ABI 13U
#define Q9A_IO_STATE_SIZE 16384U
#define Q9A_SCF_STATE_SIZE 65536U
#define Q9A_IO_AGAIN (-256)
/* Remote drives (RFM/DHF descriptors) IOMan can attach at the same time; the kernel provides
   one manager and one transport state block per drive. */
#define Q9A_REMOTE_DEVICES 4U
/* SCF keyboard events, translated to signals and EOS_BSIG by the kernel. */
#define Q9A_IO_INTR (-257)
#define Q9A_IO_QUIT (-258)
struct q9a_char_ops {
    uint32_t abi;
    void *state;
    int (*read)(void *);
    void (*write)(void *, unsigned char);
};
struct q9a_device_config { uint64_t port; uint32_t irq, baud, clock, mode, timeout_ms, slots, stride; };
typedef int (*q9a_char_init)(void *, size_t, const struct q9a_device_config *, struct q9a_char_ops *);
struct q9a_file_ops {
    uint32_t abi;
    int (*open)(void *, unsigned int, unsigned int);
    int (*read)(void *, unsigned int, void *, unsigned int, int);
    int (*write)(void *, unsigned int, const void *, unsigned int, int);
    int (*close)(void *, unsigned int);
    void (*cancel)(void *, unsigned int);
    int (*getstat)(void *, unsigned int, unsigned int, void *, size_t);
    int (*setstat)(void *, unsigned int, unsigned int, const void *, size_t);
};
typedef int (*q9a_scf_init)(void *, size_t, const struct q9a_char_ops *, const struct q9a_scf_path_options *, const struct q9a_scf_lu_options *, struct q9a_file_ops *);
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
};
typedef int (*q9a_io_init)(void *, size_t, const struct q9a_io_dependencies *, struct q9a_io_ops *);
#endif
