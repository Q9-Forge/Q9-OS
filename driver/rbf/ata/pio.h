/* ATA task-file protocol. The bus binding supplies byte register access,
 * a 16-bit data port and alternate status for the selection delay. */
#ifndef Q9_ATA_PIO_H
#define Q9_ATA_PIO_H
#include <stdint.h>
enum {
    ATA_COUNT = 2, ATA_LBA0, ATA_LBA1, ATA_LBA2, ATA_SELECT, ATA_COMMAND,
    ATA_STATUS = 7, ATA_BUSY = 128, ATA_FAULT = 32, ATA_DRQ = 8, ATA_ERROR = 1,
    ATA_IDENTIFY = 0xec, ATA_READ = 0x20, ATA_WRITE = 0x30, ATA_FLUSH = 0xe7
};

static inline void ata_delay(const ata_bus *bus)
{
    for (unsigned i = 0; i < 4; ++i) (void)ata_alt_status(bus);
}

/* DRQ is meaningful only after BSY clears. Ignore the previous command's
 * error bit while selecting, but check completion for every new command. */
static inline int ata_wait(const ata_bus *bus, int drq, int check_error)
{
    for (unsigned n = 0; n < 500000; ++n) {
        uint8_t status = ata_get(bus, ATA_STATUS);
        if (!status || status == 0xff) return 0;
        if (status & ATA_BUSY) continue;
        if (check_error && (status & (ATA_ERROR | ATA_FAULT))) return 0;
        if (!!(status & ATA_DRQ) == drq) return 1;
    }
    return 0;
}

/* Return the accessible LBA28 sector count. Reject ATAPI, CHS-only and
 * non-512-byte logical sectors before issuing any media command. */
static inline uint32_t ata_identify(const ata_bus *bus, unsigned unit)
{
    if (unit > 1) return 0;
    ata_put(bus, ATA_SELECT, 0xa0 | (unit << 4));
    ata_delay(bus);
    if (!ata_wait(bus, 0, 0)) return 0;
    for (unsigned reg = ATA_COUNT; reg <= ATA_LBA2; ++reg) ata_put(bus, reg, 0);
    ata_put(bus, ATA_COMMAND, ATA_IDENTIFY);
    ata_delay(bus);
    if (!ata_wait(bus, 1, 1)) return 0;
    uint16_t id[256];
    for (unsigned i = 0; i < 256; ++i) id[i] = ata_input(bus);
    ata_delay(bus);
    if (!ata_wait(bus, 0, 1) || (id[0] & 0x8000) || !(id[49] & 0x200)) return 0;
    if ((id[106] & 0xd000) == 0x5000 && (id[117] != 256 || id[118])) return 0;
    uint32_t sectors = id[60] | ((uint32_t)id[61] << 16);
    return sectors > 0x10000000U ? 0x10000000U : sectors;
}

static inline int ata_transfer(const ata_bus *bus, unsigned unit, uint32_t sectors,
                               uint32_t lba, uint8_t *dst, const uint8_t *src)
{
    if (unit > 1 || lba >= sectors || lba >= 0x10000000U || !!dst == !!src) return 0;
    if (!ata_wait(bus, 0, 0)) return 0;
    ata_put(bus, ATA_SELECT, 0xe0 | (unit << 4) | (lba >> 24));
    ata_delay(bus);
    if (!ata_wait(bus, 0, 0)) return 0;
    ata_put(bus, ATA_COUNT, 1);
    ata_put(bus, ATA_LBA0, (uint8_t)lba);
    ata_put(bus, ATA_LBA1, (uint8_t)(lba >> 8));
    ata_put(bus, ATA_LBA2, (uint8_t)(lba >> 16));
    ata_put(bus, ATA_COMMAND, dst ? ATA_READ : ATA_WRITE);
    ata_delay(bus);
    if (!ata_wait(bus, 1, 1)) return 0;
    for (unsigned i = 0; i < 512; i += 2) {
        if (dst) {
            uint16_t value = ata_input(bus);
            dst[i] = (uint8_t)value;
            dst[i+1] = (uint8_t)(value >> 8);
        } else {
            ata_output(bus, src[i] | ((uint16_t)src[i+1] << 8));
        }
    }
    ata_delay(bus);
    if (!ata_wait(bus, 0, 1)) return 0;
    if (src) {
        ata_put(bus, ATA_COMMAND, ATA_FLUSH);
        ata_delay(bus);
        if (!ata_wait(bus, 0, 1)) return 0;
    }
    return 1;
}
#endif
