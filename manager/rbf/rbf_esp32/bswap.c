/*-------------------------------------------------------------------------------------------------
 * File:        bswap.c
 * Description: call0 byte swap helper for the ESP32 rbf32 module. gcc turns the big-endian reads of
 *              manager/rbf/common/rbf_format.c into a 32-bit load plus __bswapsi2; the libgcc of
 *              the Espressif tool chain uses the windowed ABI, so the module brings its own (as
 *              Q9-Tools/ports/esp32/arithmetic.c does for the commands).
 * Owner:       afoe
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-12| 0.10| Initial version                                                          | afoe
 * 26-12-13| 0.11| Module name rbf32                                                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdint.h>

uint32_t __bswapsi2(uint32_t value);

/* Byte by byte with an empty asm barrier: written as one expression, gcc recognizes the byte swap
 * and calls __bswapsi2 itself (endless recursion). */
uint32_t __bswapsi2(uint32_t value)
{
    uint32_t out = 0U;
    unsigned int i;
    for (i = 0U; i < 4U; i++) {
        __asm__ volatile("" : "+a"(value));
        out = (out << 8) | (value & 0xffU);
        value >>= 8;
    }
    return out;
}
