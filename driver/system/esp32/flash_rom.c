/* Windowed ROM boundary, entirely in IRAM while flash cache is disabled.
 * ROM addresses: ESP-IDF v4.4 components/esp_rom/esp32/ld/esp32.rom.spiflash.ld.
 * CPU1 remains stopped; the call0 bridge masks interrupts on CPU0. */
#include <stdint.h>
extern void Cache_Read_Disable_rom(unsigned),Cache_Read_Enable_rom(unsigned),Cache_Flush_rom(unsigned);
extern int esp_rom_spiflash_erase_sector(uint32_t);
extern int esp_rom_spiflash_write(uint32_t,const uint32_t *,int32_t);
int q9e_flash_rom(uint32_t address,const uint32_t *data)
{
    Cache_Read_Disable_rom(0);
    int error=esp_rom_spiflash_erase_sector(address/4096);
    if(!error)error=esp_rom_spiflash_write(address,data,4096);
    Cache_Flush_rom(0);
    Cache_Read_Enable_rom(0);
    return error;
}
