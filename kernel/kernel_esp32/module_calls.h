#ifndef Q9_ESP32_MODULE_CALLS_H
#define Q9_ESP32_MODULE_CALLS_H
#include <stdint.h>
static inline uintptr_t q9e_code(uintptr_t p)
{ return p>=0x3f400000U && p<0x3f7f0000U ? p+0x00cd0000U : p; }
static inline uint32_t q9e_kcall(void *block)
{
    uint8_t *globals;
    __asm__ volatile("rur %0, threadptr":"=a"(globals));
    uint32_t (*call)(void *)=*(uint32_t(**)(void *))(globals+0xa8c);
    return call(block);
}
#endif
