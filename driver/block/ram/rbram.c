//-------------------------------------------------------------------------------------------------
// File:         rbram.c
//
// Description:  RAM disk for the 64-bit ports (module "rbram"). It is a block device without a
//               partition table: a descriptor names it with Q9_BLOCK_MANAGER_VOLUME. The memory
//               comes from the system on the first access and stays allocated. The disk starts
//               empty after every start of the system, "format" creates the file system.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 27-01-01| 0.10| Initial version: 512 MiB RAM disk /r0 of the Pi 400                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <string.h>
#include "../../../include/q9errno.h"
#include "../common/sector.h"

#ifndef Q9_RAM_DISK_MIB
#define Q9_RAM_DISK_MIB 512U
#endif
#define SECTOR_BYTES    512U
#define SECTORS_PER_MIB 2048U
#define DISK_SECTORS    (Q9_RAM_DISK_MIB * SECTORS_PER_MIB)

_Static_assert(Q9_RAM_DISK_MIB > 0U && Q9_RAM_DISK_MIB < 4096U, "RAM disk size in MiB");

static void *(*allocate)(size_t);       // system memory service, returns zeroed storage
static struct sector_device disk;       // no sectors until the memory is there
static uint8_t *memory;

//-------------------------------------------------------------------------------------------------
// Function:     transfer
// Description:  Copy one sector between the disk and a buffer.
// Parameter:    void *state                      sector_device (unused)
//               uint32_t lba                     sector number, checked by sector_request
//               void *buffer                     one sector
//               int write                        1 for a write
// Return:       int                              always 0
//-------------------------------------------------------------------------------------------------
static int transfer(void *state, uint32_t lba, void *buffer, int write)
{
    uint8_t *sector = memory + (size_t)lba * SECTOR_BYTES;
    (void)state;
    if (write) memcpy(sector, buffer, SECTOR_BYTES);
    else memcpy(buffer, sector, SECTOR_BYTES);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9a_driver_dispatch
// Description:  Driver entry. A stop keeps the memory, so the contents survive a new start of
//               the device.
// Parameter:    void *data                       private data (unused)
//               uint64_t op                      Q9D_* operation
//               uintptr_t a, b                   operands of the operation
// Return:       int64_t                          0 or negative error number
//-------------------------------------------------------------------------------------------------
int64_t q9a_driver_dispatch(void *data, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)data;
    if (op == Q9D_START) {
        const struct q9a_driver_services *services = (const struct q9a_driver_services *)a;
        if (!services || services->abi != Q9A_DRIVER_ABI || !services->allocate) return -Q9_ERR_PARAM;
        allocate = services->allocate;
        return 0;
    }
    if (!allocate) return -Q9_ERR_NOTRDY;
    if (!disk.sectors && op != Q9D_STOP) {
        if (!memory) memory = allocate((size_t)DISK_SECTORS * SECTOR_BYTES);
        if (!memory) return -Q9_ERR_MEMFUL;
        disk.sectors = DISK_SECTORS;
    }
    return sector_request(&disk, op, a, b, transfer);
}
