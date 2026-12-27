#pragma once
#include "esp_flash.h"
#include "../../network/esp32/shared.h"

/* Called on CPU0 only after CPU1 entered its uncached ROM bridge. CPU1
 * owns the aligned source block and checks the mapped result on return. */
static inline void flash_service(struct q9_radio_shared *r,uint32_t active)
{
    if(!sta_load(&r->write_pending)) return;
    uint32_t addr=r->address,src=r->buffer;
    int rc=ESP_ERR_INVALID_ARG;
    if(!(addr&4095) && addr>=0x110000 && addr<=0x3ff000 &&
       addr-active>=0x20000 && !(src&3) &&
       src>=0x3ffcd000 && src<=0x3ffff000) {
        rc=esp_flash_erase_region(NULL,addr,4096);
        if(!rc) rc=esp_flash_write(NULL,(const void *)(uintptr_t)src,addr,4096);
    }
    r->write_error=rc;
    sta_store(&r->write_pending,0);
}
