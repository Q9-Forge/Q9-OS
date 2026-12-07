//-------------------------------------------------------------------------------------------------
// File:         q9ata_x86.c
//
// Description:  x86 IDE/ATA PIO LBA28 block driver (module "ata"): reads and writes 512-byte
//               sectors on primary/secondary IDE ports (default 0x1F0, master/slave).
//               Position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rbfdrv_x86.h"

#define ATA_REG_DATA        0U
#define ATA_REG_ERROR       1U
#define ATA_REG_SECCNT      2U
#define ATA_REG_LBA0        3U
#define ATA_REG_LBA1        4U
#define ATA_REG_LBA2        5U
#define ATA_REG_HDDEVSEL    6U
#define ATA_REG_STATUS      7U
#define ATA_REG_COMMAND     7U
#define ATA_ALT_STATUS_OFF  0x206U      // 0x3F6 for primary (0x1F0)

#define ATA_SR_ERR          0x01U
#define ATA_SR_DRQ          0x08U
#define ATA_SR_DF           0x20U
#define ATA_SR_DRDY         0x40U
#define ATA_SR_BSY          0x80U

#define ATA_CMD_READ_PIO    0x20U
#define ATA_CMD_WRITE_PIO   0x30U
#define ATA_CMD_CACHE_FLUSH 0xE7U

#define ERR_OK              0U
#define ERR_READ            0xF4U
#define ERR_WRITE           0xF5U
#define ERR_NOTRDY          0xF6U

typedef struct {
    Q9_RbfDrvDispatch dispatch;
    uint16_t port;
    uint16_t alt_port;
    uint8_t drive;
    uint8_t pad[3];
} Q9ATAX_State;

#pragma GCC visibility push(hidden)

static uint8_t inb(uint16_t port)
{
    uint8_t v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void outb(uint16_t port, uint8_t v)
{
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port));
}

static uint16_t inw(uint16_t port)
{
    uint16_t v;
    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void outw(uint16_t port, uint16_t v)
{
    __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port));
}

static void io_delay(const Q9ATAX_State *st)
{
    (void)inb(st->alt_port);
    (void)inb(st->alt_port);
    (void)inb(st->alt_port);
    (void)inb(st->alt_port);
}

static int wait_not_busy(const Q9ATAX_State *st)
{
    uint32_t spin;

    for (spin = 0U; spin < 500000U; ++spin) {
        if ((inb((uint16_t)(st->port + ATA_REG_STATUS)) & ATA_SR_BSY) == 0U)
            return 1;
    }
    return 0;
}

static int wait_drq(const Q9ATAX_State *st)
{
    uint32_t spin;

    for (spin = 0U; spin < 500000U; ++spin) {
        uint8_t sr = inb((uint16_t)(st->port + ATA_REG_STATUS));
        if ((sr & (ATA_SR_ERR | ATA_SR_DF)) != 0U)
            return 0;
        if ((sr & ATA_SR_BSY) == 0U && (sr & ATA_SR_DRQ) != 0U)
            return 1;
    }
    return 0;
}

static void select_lba28(const Q9ATAX_State *st, uint32_t lba)
{
    uint8_t head = (uint8_t)(0xE0U | ((st->drive & 1U) << 4) | ((lba >> 24) & 0x0FU));

    outb((uint16_t)(st->port + ATA_REG_HDDEVSEL), head);
    io_delay(st);
    outb((uint16_t)(st->port + ATA_REG_SECCNT), 1U);
    outb((uint16_t)(st->port + ATA_REG_LBA0), (uint8_t)(lba & 0xFFU));
    outb((uint16_t)(st->port + ATA_REG_LBA1), (uint8_t)((lba >> 8) & 0xFFU));
    outb((uint16_t)(st->port + ATA_REG_LBA2), (uint8_t)((lba >> 16) & 0xFFU));
}

uint32_t q9atax_init(void *drv_globals, Q9_DevList *dev)
{
    Q9ATAX_State *st = (Q9ATAX_State *)drv_globals;
    uint16_t port = (uint16_t)(uintptr_t)dev->port;

    if (port == 0U)
        port = 0x1F0U;
    st->port = port;
    st->alt_port = (uint16_t)(port + ATA_ALT_STATUS_OFF);
    st->drive = (uint8_t)(dev->unit & 1U);

    // Disable IDE interrupts (polled PIO mode) and check drive presence.
    outb(st->alt_port, 0x02U);
    outb((uint16_t)(port + ATA_REG_HDDEVSEL), (uint8_t)(0xE0U | ((st->drive & 1U) << 4)));
    io_delay(st);
    if (inb((uint16_t)(port + ATA_REG_STATUS)) == 0xFFU)
        return ERR_NOTRDY;
    return ERR_OK;
}

uint32_t q9atax_term(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return ERR_OK;
}

uint32_t q9atax_read_sec(void *drv_globals, Q9_DevList *dev, uint32_t lba, uint8_t *buf)
{
    const Q9ATAX_State *st = (const Q9ATAX_State *)drv_globals;
    uint32_t i;

    (void)dev;
    if (!wait_not_busy(st))
        return ERR_NOTRDY;
    select_lba28(st, lba);
    outb((uint16_t)(st->port + ATA_REG_COMMAND), ATA_CMD_READ_PIO);
    io_delay(st);
    if (!wait_drq(st))
        return ERR_READ;
    for (i = 0U; i < 256U; ++i) {
        uint16_t w = inw((uint16_t)(st->port + ATA_REG_DATA));
        buf[i * 2U + 0U] = (uint8_t)(w & 0xFFU);
        buf[i * 2U + 1U] = (uint8_t)((w >> 8) & 0xFFU);
    }
    io_delay(st);
    return ERR_OK;
}

uint32_t q9atax_write_sec(void *drv_globals, Q9_DevList *dev, uint32_t lba, const uint8_t *buf)
{
    const Q9ATAX_State *st = (const Q9ATAX_State *)drv_globals;
    uint32_t i;

    (void)dev;
    if (!wait_not_busy(st))
        return ERR_NOTRDY;
    select_lba28(st, lba);
    outb((uint16_t)(st->port + ATA_REG_COMMAND), ATA_CMD_WRITE_PIO);
    io_delay(st);
    if (!wait_drq(st))
        return ERR_WRITE;
    for (i = 0U; i < 256U; ++i) {
        uint16_t w = (uint16_t)(buf[i * 2U] | ((uint16_t)buf[i * 2U + 1U] << 8));
        outw((uint16_t)(st->port + ATA_REG_DATA), w);
    }
    outb((uint16_t)(st->port + ATA_REG_COMMAND), ATA_CMD_CACHE_FLUSH);
    io_delay(st);
    if (!wait_not_busy(st))
        return ERR_WRITE;
    return ERR_OK;
}

#pragma GCC visibility pop
