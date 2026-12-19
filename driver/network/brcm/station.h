#pragma once
#include "q9driver.h"
#include "firmware.h"

/* Common data path for a probed FullMAC station. */
static inline int64_t brcm_station_io(void *state,uint64_t op,uintptr_t a,uintptr_t b)
{
    struct brcm_boot *boot=state;
    if(op==Q9D_STATUS && a && b==6 && boot->keyed && boot->link) {
        for(unsigned i=0;i<6;i++) ((uint8_t *)a)[i]=boot->mac[i];
        return 0;
    }
    if(op==Q9D_STATUS && !a && !b) return 1;
    if(op==Q9D_NET_MTU) return 480;
    /* Pace inbound bursts while the polled SDIO FIFO is being drained. */
    if(op==Q9D_NET_RX_BURST) return 1;
    if(op==Q9D_CONNECTED) return boot->link && boot->keyed;
    if(op==Q9D_READ && a) return brcm_receive(boot,(void *)a,b);
    if(op==Q9D_WRITE && a) return brcm_send(boot,(const void *)a,b);
    return -1;
}
