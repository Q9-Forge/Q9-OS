/* Installer-only BIOS activation. No general sector write operation. */
#ifndef Q9_INSTALL_H
#define Q9_INSTALL_H
#include "q9media.h"
#define Q9_SS_BOOT_SWITCH 0x5144U
#define Q9_SS_FILE_RUN 0x5145U
struct q9_boot_switch {
    struct q9_volume_id id;
    uint8_t before[512], code[440];
};
struct q9_file_run {
    uint32_t offset, sector, count;
};
#endif
