/* Board-independent EL1 boot contract. All ranges are physical, [start,end). */
#ifndef Q9A_BOOT_ENVIRONMENT_H
#define Q9A_BOOT_ENVIRONMENT_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_BOOT_ENV_MAGIC UINT64_C(0x5142454e56303031)
#include "../kernel_common/boot_memory.h"
#define Q9A_BOOT_ENV_ABI 2U
#define Q9A_BOOT_MEMORY_RANGES 64U
struct q9a_boot_environment {
    uint64_t magic,abi,size;
    uint64_t loader_start,loader_end;
    uint64_t stream_start,stream_size;
    uint64_t module_start,module_size;
    const void *firmware_context;
    void (*activate_memory)(void); /* optional loader-owned MMU/cache setup */
    struct q9_boot_memory memory;
};
static inline uint64_t q9a_memory_count(const struct q9a_boot_environment *e)
{ return q9_boot_u32(e->memory.bytes+8); }
static inline uint64_t q9a_memory_start(const struct q9a_boot_environment *e,uint64_t i)
{ const unsigned char *p=e->memory.bytes+16+i*24;return ((uint64_t)q9_boot_u32(p)<<32)|q9_boot_u32(p+4); }
static inline uint64_t q9a_memory_length(const struct q9a_boot_environment *e,uint64_t i)
{ const unsigned char *p=e->memory.bytes+24+i*24;return ((uint64_t)q9_boot_u32(p)<<32)|q9_boot_u32(p+4); }
static inline uint64_t q9a_memory_end(const struct q9a_boot_environment *e,uint64_t i)
{ return q9a_memory_start(e,i)+q9a_memory_length(e,i); }
#define Q9A_PLATFORM_ABI 1U
enum q9a_power_operation { Q9A_POWER_OFF, Q9A_POWER_RESET };
struct q9a_platform_ops {
    uint64_t abi;
    void (*idle)(void);
    void (*power)(uint64_t);
    int (*firmware_call)(volatile uint32_t *);
};
typedef int (*q9a_platform_init)(struct q9a_platform_ops *);
#endif
