/* Native ARM64 IOMan/module interfaces. EL1 pointers never cross into headers. */
#ifndef Q9A_IO_H
#define Q9A_IO_H
#include <stdint.h>
#include <stddef.h>
#include "scf_options.h"
#include "rfm.h"
#include "drivers/native.h"
#define Q9A_IO_ABI 23U
#define Q9A_CHAR_STATE_SIZE 4096U
#define Q9A_IO_STATE_SIZE 32768U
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
    int (*control)(void *, uint32_t);
    /* Optional synchronous output. The source is borrowed for this call only. */
    void (*write_span)(void *, const unsigned char *, unsigned int);
    int (*get_status)(void *, uint32_t, void *, size_t);
};
struct q9a_device_config { uint64_t port; uint32_t irq, baud, clock, mode, timeout_ms, slots, stride; };
struct q9a_module_view;
/* Driver-owned descriptor extensions use only generic lifetime services. */
/* Only a selector may request creation of a numbered descriptor. */
struct q9a_instance_request { char name[33]; uint32_t port; };
struct q9a_session {
    const char *program;
    uint32_t pid, volume, signal;
    uint64_t generation;
};
typedef void (*q9a_session_hook)(void *,struct q9a_session *);
struct q9a_device_environment {
    const struct q9a_module_view *descriptor;
    void *context;
    int (*acquire)(void *,const char *,unsigned,uint64_t,struct q9a_driver_instance *);
    int (*quiesce)(void *,const struct q9a_driver_instance *,size_t);
    struct q9a_driver_services services;
    const void *boot_context;
    /* Optional secondary pathname for the same SCF state (32 bytes plus NUL). */
    char *alias;
    /* Selector descriptors dispatch init with null state/ops. The driver
       chooses a candidate index, IOMan owns path lifetime and linking. */
    int (*available)(void *,const char *);
    unsigned *selection;
    struct q9a_instance_request *instance;
    q9a_session_hook *session;
    void (**terminate)(void *);
    void *(*allocate)(size_t);
    void (*release)(void *, size_t);
};
#define Q9A_CONSOLE_POLL 0x10000U
typedef int (*q9a_char_init)(void *, size_t, const struct q9a_device_config *, struct q9a_char_ops *, const struct q9a_device_environment *);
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
    /* Generic private-state module instantiation; IOMan owns device policy. */
    int (*instantiate)(void *,const struct q9a_module_view *,uint64_t,struct q9a_native_allocation *);
    struct q9a_driver_services services;
    const void *boot_context;
    const char *system_device;
    int (*send_signal)(uint32_t,uint32_t);
    const char *(*program)(uint32_t);
    /* Register a resident descriptor with one link owned by the attachment. */
    int (*create_descriptor)(void *,const struct q9a_module_view *,
                             const struct q9a_instance_request *,struct q9a_module_view *);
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
