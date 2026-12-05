#include <stdint.h>
#include "memory.h"
#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
int q9_pi_mailbox(volatile uint32_t *message)
{
    uint32_t address=(uint32_t)(uintptr_t)message|8;
    for(unsigned int timeout=0;timeout<10000000;timeout++) {
        if(!(REG32(0xfe00b898)&0x80000000)) {
            __asm__ volatile("dsb sy":::"memory");REG32(0xfe00b8a0)=address;
            for(unsigned int waiting=0;waiting<10000000;waiting++) {
                if(!(REG32(0xfe00b898)&0x40000000) && REG32(0xfe00b880)==address) {
                    __asm__ volatile("dsb sy":::"memory");return message[1]==0x80000000;
                }
            }
            return 0;
        }
    }
    return 0;
}
int q9_pi_memory_reservations(struct q9_memory_map *map)
{
    volatile uint32_t request[8] __attribute__((aligned(16)))={32,0,0x10006,8,0,0,0,0};
    if(!q9_pi_mailbox(request) || request[4]!=0x80000008 || !request[6]) return 0;
    return q9_memory_exclude(map,request[5],request[6]);
}
