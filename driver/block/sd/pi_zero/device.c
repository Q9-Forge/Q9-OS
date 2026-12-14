/* BCM2835 routes the first EMMC controller to the microSD socket on ALT3. */
#include "bcm_board.h"
#define SD_BASE 0x20300000U
#define SD_CLOCK Q9_SD_EMMC
#define SD_NAME "EMMC"
static int prepare(void)
{
    volatile uint32_t *gpio = (void *)0x20200000;
    /* Disconnect the Wi-Fi SDIO alternate function if firmware selected it. */
    uint32_t pins = gpio[3];
    for (unsigned shift = 12; shift <= 27; shift += 3)
        if (((pins >> shift) & 7) == 7) pins &= ~(7U << shift);
    gpio[3] = pins;
    gpio[4] |= 0x3f000000U; /* CLK and CMD */
    gpio[5] |= 0xfffU;      /* DAT0..3 */
    q9_bcm_barrier();
    return 0;
}
#include "../bcm/device.h"
