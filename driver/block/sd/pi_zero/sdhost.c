/* BCM2835 SD0 on GPIO48..53. The firmware loader used SD1 on ALT3. */
#include "bcm_board.h"
#define SD_BASE 0x20202000U
#define SD_CLOCK 4U /* VideoCore core clock */
#define SD_NAME "SDHOST"
static int prepare(void)
{
    volatile uint32_t *gpio=(void *)0x20200000;
    volatile uint32_t *clock=(void *)0x2030002c;
    *clock &= ~4U; /* gate the loader's SDHCI clock before changing pins */
    q9_bcm_barrier();
    gpio[4]=(gpio[4]&~(63U<<24))|(0x24U<<24);
    gpio[5]=(gpio[5]&~0xfffU)|0x924U;
    q9_bcm_barrier();
    return 0;
}
#include "../bcm/device.h"
