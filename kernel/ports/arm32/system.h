#pragma once
#include "q9driver.h"
/* Privileged per-core binding shared by the monitor and resident adapters. */
struct q9_net_job;
struct arm_services {
    uint32_t (*call)(void *);
    int (*wm)(unsigned, uintptr_t, unsigned);
    void (*poll)(void);
    struct q9a_driver_instance disk;
    int (*socket_path)(struct q9_net_job *,void *);
};
static inline struct arm_services *arm_services(void)
{
    struct arm_services *s;
    __asm__ volatile("mrc p15,0,%0,c13,c0,4":"=r"(s));
    return s;
}
