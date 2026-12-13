/* Read-only slot selection after the board adapter has mounted its FAT volume.
 * Never consider the uncommitted staging file. Reuse one staging buffer. */
#ifndef Q9_BOOT_FAT_H
#define Q9_BOOT_FAT_H
#include "../../include/q9boot_slots.h"
typedef int (*q9_boot_accept)(const unsigned char *, unsigned, void *);

static inline unsigned q9_boot_select(void *data, unsigned limit,
                                     q9_boot_accept accept, void *context,
                                     int *backup)
{
    for (int slot = 0; slot < 2; ++slot) {
        FIL file;
        UINT got = 0;
        if (f_open(&file, slot ? Q9_BOOT_BACKUP : Q9_BOOT_PRIMARY, FA_READ) != FR_OK)
            continue;
        FSIZE_t size = f_size(&file);
        int ok = size && size <= limit &&
                 f_read(&file, data, (UINT)size, &got) == FR_OK && got == size;
        if (f_close(&file) == FR_OK && ok && accept(data, got, context)) {
            *backup = slot;
            return got;
        }
    }
    return 0;
}
#endif
