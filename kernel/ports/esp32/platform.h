/* Boot-resident platform-module ABI. CPU context and Q9 services stay in the
 * kernel; the module owns the board console, timer and physical flash writes. */
#ifndef Q9E_PLATFORM_H
#define Q9E_PLATFORM_H
#include <stdint.h>
#include "../../paramblock/q9k_boot.h"
#define Q9E_PLATFORM_ABI 2U
struct q9e_platform_ops {
    uint32_t abi,size;
    void *context;
    void (*put)(unsigned char);
    void (*timer_init)(void *,uint32_t);
    void (*timer_ack)(void *);
    void (*timer_enable)(void *);
    void (*idle)(void);
    void (*halt)(void);
    void (*reset)(void);
    uint32_t (*write_sector)(void *,uint32_t,const uint8_t *);
};
typedef uint32_t (*q9e_platform_init)(struct q9e_platform_ops *);
struct q9e_boot_handoff {
    struct q9x_boot_handoff common;
    uint32_t platform,boot_lsn;
};
#define Q9E_HANDOFF ((struct q9e_boot_handoff *)0x3ffdc000U)
uint32_t Q9E_BindPlatform(void);
void Q9E_PlatformIdle(void);
#endif
