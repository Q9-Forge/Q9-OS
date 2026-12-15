/* BCM2711 EMMC2, with firmware-controlled I/O voltage. */
#include "bcm_board.h"
#define SD_BASE 0xfe340000U
#define SD_CLOCK Q9_SD_EMMC2
#define SD_NAME "EMMC2"
static int prepare(void);
#include "../bcm/device.h"
static int prepare(void)
{
    uint32_t value;
    /* Pi 4 family SD I/O voltage select is firmware GPIO 132. The boot
     * firmware may leave it in 1.8V mode; explicitly return to 3.3V. */
    if(property(0x38041,132,0,&value)) { text("SD: voltage setup failed\r\n");return -1; }
    uint32_t t=millis(0);while((uint32_t)(millis(0)-t)<5) {}
    return 0;
}
