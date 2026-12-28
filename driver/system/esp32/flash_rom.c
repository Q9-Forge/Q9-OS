/* Windowed ROM boundary, entirely in IRAM while flash cache is disabled.
 * ROM addresses: ESP-IDF v4.4 components/esp_rom/esp32/ld/esp32.rom.spiflash.ld.
 * Bare metal stops CPU1. The radio build delegates flash to CPU0. */
#include <stdint.h>
#ifdef Q9E_RADIO
#include "../../network/esp32/shared.h"
#endif
extern void Cache_Read_Disable_rom(unsigned),Cache_Read_Enable_rom(unsigned),Cache_Flush_rom(unsigned);
extern int esp_rom_spiflash_erase_sector(uint32_t);
extern int esp_rom_spiflash_write(uint32_t,const uint32_t *,int32_t);
int q9e_flash_rom(uint32_t address,const uint32_t *data)
{
#ifdef Q9E_RADIO
    /* CPU1 runs exclusively in IRAM until CPU0 finishes the flash transaction.
     * Never return to flash while the erase or program is outstanding. */
    struct q9_radio_shared *r=Q9_RADIO;
    if(sta_load(&r->flash_ready)!=Q9_RADIO_MAGIC || sta_load(&r->write_pending)) return 1;
    Cache_Read_Disable_rom(1);
    r->address=address;
    r->buffer=(uintptr_t)data;
    sta_store(&r->write_pending,1);
    while(sta_load(&r->write_pending)) {}
    int error=r->write_error;
    Cache_Flush_rom(1);
    Cache_Read_Enable_rom(1);
    return error;
#else
    Cache_Read_Disable_rom(0);
    int error=esp_rom_spiflash_erase_sector(address/4096);
    if(!error)error=esp_rom_spiflash_write(address,data,4096);
    Cache_Flush_rom(0);
    Cache_Read_Enable_rom(0);
    return error;
#endif
}
