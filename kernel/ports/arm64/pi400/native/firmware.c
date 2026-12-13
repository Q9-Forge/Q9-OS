#include <stdint.h>
#include "../../../../core/fdt/memory.h"
#include "mailbox.h"
int q9_pi_mailbox(volatile uint32_t *message)
{
    return q9_pi_property_call(message);
}
int q9_pi_gpu_range(uint32_t *start,uint32_t *length)
{
    volatile uint32_t request[8] __attribute__((aligned(16)))={32,0,0x10006,8,0,0,0,0};
    if(!q9_pi_mailbox(request) || request[4]!=0x80000008 || !request[6]) return 0;
    *start=request[5]; *length=request[6];
    return 1;
}
int q9_pi_memory_reservations(struct q9_memory_map *map)
{
    uint32_t start,length;
    return q9_pi_gpu_range(&start,&length) && q9_memory_exclude(map,start,length);
}
