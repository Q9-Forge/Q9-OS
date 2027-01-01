/* Character driver source interface. No path layout or CPU calling convention. */
#ifndef Q9_CHAR_H
#define Q9_CHAR_H
#include "q9driver.h"
#include "q9io_abi.h"
#define Q9A_IO_EOF (-211)
#define Q9A_IO_ABI 23U
#define Q9A_IO_SPAN 4096U
/* Internal successful result with input ownership retained. */
#define Q9A_IO_MORE 0x40000000
#define Q9A_IO_AGAIN (-256)
/* SCF keyboard events, translated to signals and EOS_BSIG by the kernel. */
#define Q9A_IO_INTR (-257)
#define Q9A_IO_QUIT (-258)
#define Q9_CHAR_HAS_SET_STATUS 1
struct q9a_char_ops {
    uint32_t abi;
    void *state;
    int (*read)(void *);
    void (*write)(void *, unsigned char);
    /* Q9A_SS_READY returns a count without consuming data, or Q9A_IO_EOF. */
    int (*control)(void *, uint32_t);
    /* Optional synchronous output. The source is borrowed for this call only. */
    void (*write_span)(void *, const unsigned char *, unsigned int);
    int (*get_status)(void *, uint32_t, void *, size_t);
    /* Optional Q$SetStt codes the manager does not handle itself. Callers zero
       the structure, so drivers that predate this member leave it null. */
    int (*set_status)(void *, uint32_t, const void *, size_t);
    /* Optional flow control: nonzero when write can take this many more bytes.
       An idle device takes at least Q9A_IO_SPAN. Without it write never fails. */
    int (*accepts)(void *, unsigned int);
};
struct q9a_device_config { uint64_t port; uint32_t irq, baud, clock, mode, timeout_ms, slots, stride; };
struct q9a_module_view;
/* Driver-owned descriptor extensions use only generic lifetime services. */
/* Only a selector may request creation of a numbered descriptor. */
struct q9a_instance_request { char name[33]; uint32_t port; };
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
#endif
