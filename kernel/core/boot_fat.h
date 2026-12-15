/* Read-only slot selection after the board adapter has mounted its FAT volume.
 * Never consider the uncommitted staging file. Reuse one staging buffer. */
#ifndef Q9_BOOT_FAT_H
#define Q9_BOOT_FAT_H
#include "../../include/q9boot_slots.h"
#ifndef Q9_BOOT_DIRECTORY
#define Q9_BOOT_DIRECTORY ""
#endif
typedef int (*q9_boot_accept)(const unsigned char *, unsigned, void *);

static inline unsigned q9_boot_fat_read(const char *name, void *data, unsigned limit)
{
    FIL file;
    UINT got = 0;
    if (f_open(&file, name, FA_READ) != FR_OK) return 0;
    FSIZE_t size = f_size(&file);
    int ok = size && size <= limit &&
             f_read(&file, data, (UINT)size, &got) == FR_OK && got == size;
    return f_close(&file) == FR_OK && ok ? got : 0;
}

static inline unsigned q9_boot_select(void *data, unsigned limit,
                                     q9_boot_accept accept, void *context,
                                     int *backup)
{
    for (int slot = 0; slot < 2; ++slot) {
        unsigned got = q9_boot_fat_read(slot ? Q9_BOOT_DIRECTORY Q9_BOOT_BACKUP : Q9_BOOT_DIRECTORY Q9_BOOT_PRIMARY, data, limit);
        if (got && accept(data, got, context)) {
            *backup = slot;
            return got;
        }
    }
    return 0;
}
#endif
