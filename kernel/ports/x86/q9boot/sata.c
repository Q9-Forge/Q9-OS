/* Read the Q9 root boot stream without a kernel, interrupts or disk writes. */
#include "ahci_host.h"
#include "ff.h"
#include "diskio.h"
#include "boot_fat.h"
#include <string.h>

static struct ahci disk;
static uint8_t dma[AHCI_BYTES] __attribute__((aligned(1024)));
static FATFS fs;
static unsigned reads_left;

DSTATUS disk_status(BYTE unit)
{
    return unit || !disk.ready || !disk.slice.count ? STA_NOINIT : 0;
}

DSTATUS disk_initialize(BYTE unit)
{
    return disk_status(unit);
}

DRESULT disk_read(BYTE unit, BYTE *out, LBA_t sector, UINT count)
{
    if (disk_status(unit) || !count || count > reads_left ||
        (uint64_t)sector + count > disk.slice.count)
        return RES_ERROR;
    reads_left -= count; /* Bound malformed directory chains. */
    uint64_t lba = disk.slice.start + sector;
    while (count--) {
        if (ahci_read(&disk, lba++, out)) return RES_ERROR;
        out += 512;
    }
    return RES_OK;
}

static unsigned read_file(const char *name, void *data, unsigned limit)
{
    FIL file;
    UINT got = 0;
    if (f_open(&file, name, FA_READ) != FR_OK) return 0;
    unsigned size = f_size(&file);
    int ok = size && size <= limit && f_read(&file, data, size, &got) == FR_OK && got == size;
    return f_close(&file) == FR_OK && ok ? size : 0;
}

unsigned sata_boot_read(void *data, unsigned limit, q9_boot_accept accept, void *ctx, int *backup)
{
    if (bind_ahci_host(&disk, 0, dma)) return 0;
    unsigned size = 0;
    reads_left = 4096 + limit / 512;
    if (!ahci_start(&disk) && !ahci_select_q9(&disk)) {
        char marker[8];
        if (f_mount(&fs, "", 1) == FR_OK && fs.fs_type == FS_FAT32 &&
            read_file(Q9_BOOT_DIRECTORY "SYS/Q9READY", marker, sizeof(marker)) == sizeof(marker) &&
            !memcmp(marker, "Q9ROOT1\r", sizeof(marker)))
            size = q9_boot_select(data, limit, accept, ctx, backup);
        f_mount(0, "", 0);
    }
    /* The DMA buffer is inside the permanently reserved loader area. */
    return ahci_stop(&disk) ? 0 : size;
}

void boot_report(const char *text)
{
    while (*text) {
        unsigned timeout = 100000;
        uint8_t status;
        do {
            __asm__ volatile("inb %1, %0" : "=a"(status) : "d"((uint16_t)0x3fd));
            if (!--timeout) return;
        } while (!(status & 32));
        __asm__ volatile("outb %0, %1" :: "a"(*text++), "d"((uint16_t)0x3f8));
    }
}
