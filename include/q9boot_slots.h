/* Bootfile names are relative to the root of a single FAT volume. */
#ifndef Q9_BOOT_SLOTS_H
#define Q9_BOOT_SLOTS_H
#include "../kernel/core/module_format.h"

/* The boot volume holds the files the firmware and the loader read. It is the
 * system disk /dd unless a port keeps the two apart (Pi 400: FAT and RBF). */
#ifndef Q9_BOOT_VOLUME
#define Q9_BOOT_VOLUME "/dd"
#endif
#define Q9_BOOT_PRIMARY "q9boot"
#define Q9_BOOT_BACKUP  "q9boot.old"
#define Q9_BOOT_STAGE   "q9boot.new"
#define Q9_BOOT_LIMIT   (1024U * 1024U)

/* Validate the header, declared size, parity, CRC and entry before using
 * this module or stepping to its successor. */
static inline unsigned q9_boot_module(const uint8_t *p, size_t left, unsigned sync)
{
    if (left < Q9A_MODULE_HEADER) return 0;
    unsigned n = q9a_read32(p + 4), entry = q9a_read32(p + 36);
    if (n > left || !q9_module_integrity(p, n, sync) || !q9a_read16(p + 18) ||
        (entry && (entry < Q9A_MODULE_HEADER || entry >= n - 4))) return 0;
    return n;
}

static inline int q9_boot_kernel(const uint8_t *p)
{
    const uint8_t *name = p + q9a_read32(p + 12);
    return q9a_read16(p + 18) == 0x0c01 && q9a_read32(p + 36) &&
           name[0]=='k' && name[1]=='e' && name[2]=='r' && name[3]=='n' &&
           name[4]=='e' && name[5]=='l' && !name[6];
}

/* Compare identities after validating both modules. Editions may differ. */
static inline int q9_boot_same_module(const uint8_t *a, const uint8_t *b)
{
    if (q9a_read16(a+18) != q9a_read16(b+18)) return 0;
    a += q9a_read32(a+12);
    b += q9a_read32(b+12);
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

/* Only call after validating and reading back the closed staging file.
 * Keep a known backup when the primary is absent or already corrupt.
 * An I/O failure while examining the primary must abort before this point. */
static inline int q9_publish_staged(int dir, int valid_primary, const char *leaf,
                                  const char *stage_leaf, const char *backup_leaf,
                                  const char *primary,
                                  const char *backup, int (*remove_file)(const char *),
                                  int (*move)(int,const char *,const char *))
{
    if (valid_primary) {
        if (remove_file(backup) || move(dir,leaf,backup_leaf))
            return -1;
    } else if (remove_file(primary)) return -1;
    if (!move(dir,stage_leaf,leaf)) return 0;
    if (valid_primary && move(dir,backup_leaf,leaf)) return -2;
    return -1;
}

static inline int q9_boot_publish(int dir, int valid_primary, const char *primary,
                                  const char *backup, int (*remove_file)(const char *),
                                  int (*move)(int,const char *,const char *))
{
    return q9_publish_staged(dir,valid_primary,Q9_BOOT_PRIMARY,Q9_BOOT_STAGE,
                             Q9_BOOT_BACKUP,primary,backup,remove_file,move);
}
#endif
