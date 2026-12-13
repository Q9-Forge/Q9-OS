#ifndef Q9X86_PLATFORM_API_H
#define Q9X86_PLATFORM_API_H

#include <stdint.h>

#define Q9X86_PLATFORM_ABI 2U

typedef struct {
    uint32_t abi;
    uint32_t size;
    void (*pic_init)(void);
    void (*pic_unmask)(uint8_t irq);
    void (*pic_eoi)(uint8_t irq);
    void (*pit_init)(uint32_t hz);
    void (*reset)(void);
} Q9X86_PlatformOps;

uint32_t Q9X86_PlatformBindModules(void);
const Q9X86_PlatformOps *Q9X86_Platform(void);

#endif
