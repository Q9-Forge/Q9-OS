//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_devtab.c
//
// Description:  Device table, attach and detach of the 68k I/O manager.
//               - An entry is PREPARING from its reservation until the driver init succeeded;
//                 an attach of the same device meanwhile gets Q9_ERR_DEVBSY.
//               - Failures are undone in reverse order (storage, links, entry).
//               - If the driver's term entry fails, the device stays attached, so nothing is
//                 released while the driver still owns the hardware.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k_devtab.h"

//-------------------------------------------------------------------------------------------------
// Function:     devtab_clear
// Description:  Sets an entry back to FREE with all fields zero.
// Parameter:    Q9IOMAN_DevEntry *e              entry
// Return:       void
//-------------------------------------------------------------------------------------------------
static void devtab_clear(Q9IOMAN_DevEntry *e)
{
    e->driver = 0;
    e->statics = 0;
    e->descriptor = 0;
    e->manager = 0;
    e->users = 0;
    e->state = Q9IOMAN_DEV_FREE;
    e->static_size = 0;
    e->reserved0 = 0;
    e->reserved1 = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devtab_init
// Description:  Marks every entry of a device table as free.
// Parameter:    Q9IOMAN_DevEntry *table          table (null is ignored)
//               Q9IOMAN_u16 capacity             number of entries
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9ioman_68k_devtab_init(Q9IOMAN_DevEntry *table, Q9IOMAN_u16 capacity)
{
    Q9IOMAN_u16 i;

    if (table == 0)
        return;
    for (i = 0; i < capacity; ++i)
        devtab_clear(&table[i]);
}

//-------------------------------------------------------------------------------------------------
// Function:     devtab_prepare_static
// Description:  Clears new static storage and stores the port address in its first long word.
// Parameter:    Q9IOMAN_Addr statics             start of the storage
//               Q9IOMAN_u32 size                 size in bytes
//               Q9IOMAN_u32 port                 port address from the descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void devtab_prepare_static(Q9IOMAN_Addr statics, Q9IOMAN_u32 size, Q9IOMAN_u32 port)
{
    unsigned char *s = (unsigned char *)statics;
    Q9IOMAN_u32 i;

    for (i = 0; i < size; ++i)
        s[i] = 0;
    s[0] = (unsigned char)(port >> 24);
    s[1] = (unsigned char)(port >> 16);
    s[2] = (unsigned char)(port >> 8);
    s[3] = (unsigned char)port;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_attach
// Description:  Attaches a device. A device that is already attached gets one more user; its
//               new links are given back at once. Otherwise a free entry is filled: bind,
//               check the access mode against the device mode, allocate and prepare the static
//               storage, call the driver init.
// Parameter:    Q9IOMAN_DevEntry *table          device table
//               Q9IOMAN_u16 capacity             number of entries
//               const char *name                 device name
//               Q9IOMAN_u16 mode                 requested access (bit 0 read, bit 1 write)
//               Q9IOMAN_Addr frame               caller's register frame for the driver (or 0)
//               Q9IOMAN_DevEntry **entry         receives the table entry
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_attach(Q9IOMAN_DevEntry *table, Q9IOMAN_u16 capacity,
                                  const char *name, Q9IOMAN_u16 mode, Q9IOMAN_Addr frame,
                                  Q9IOMAN_DevEntry **entry, Q9IOMAN_u16 *error)
{
    Q9IOMAN_DeviceBinding b;
    Q9IOMAN_DeviceDesc desc;
    Q9IOMAN_ManagerEntries me;
    Q9IOMAN_DriverEntries de;
    Q9IOMAN_DevEntry *e;
    Q9IOMAN_DevEntry *free_entry;
    Q9IOMAN_Status status;
    Q9IOMAN_u16 i;
    Q9IOMAN_u32 size;
    Q9IOMAN_u32 granted;
    Q9IOMAN_u32 code;
    Q9IOMAN_Addr statics;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_PARAM;
    if (table == 0 || capacity == 0 || name == 0 || entry == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *entry = 0;

    status = q9ioman_68k_bind(name, &b, &desc, &me, &de, error);
    if (status != Q9IOMAN_OK)
        return status;
    if ((mode & 0x03U) & ~((Q9IOMAN_u16)desc.mode)) {
        q9ioman_68k_unbind(&b);
        *error = Q9_ERR_BMODE;
        return Q9IOMAN_E_WRONG_MODE;
    }

    free_entry = 0;
    for (i = 0; i < capacity; ++i) {
        e = &table[i];
        if (e->state == Q9IOMAN_DEV_FREE) {
            if (free_entry == 0)
                free_entry = e;
            continue;
        }
        if (e->descriptor != b.descriptor)
            continue;
        // Already attached: the entry keeps the links of the first attach.
        q9ioman_68k_unbind(&b);
        if (e->state != Q9IOMAN_DEV_READY || e->users == 0xffffU) {
            *error = Q9_ERR_DEVBSY;
            return Q9IOMAN_E_BUSY;
        }
        e->users = (Q9IOMAN_u16)(e->users + 1);
        *entry = e;
        *error = 0;
        return Q9IOMAN_OK;
    }
    if (free_entry == 0) {
        q9ioman_68k_unbind(&b);
        *error = Q9_ERR_DEVOVF;
        return Q9IOMAN_E_REGISTRY_FULL;
    }

    e = free_entry;
    e->state = Q9IOMAN_DEV_PREPARING;
    e->users = 0;
    e->descriptor = b.descriptor;
    e->manager = b.manager;
    e->driver = b.driver;

    size = de.static_size < Q9IOMAN_DEV_SYSIO_SIZE ? Q9IOMAN_DEV_SYSIO_SIZE : de.static_size;
    statics = 0;
    granted = 0;
    code = q9ioman_68k_alloc(size, &statics, &granted);
    if (code != 0 || statics == 0 || granted < size) {
        if (code == 0 && statics != 0)
            q9ioman_68k_free(granted, statics);
        devtab_clear(e);
        q9ioman_68k_unbind(&b);
        *error = code != 0 ? (Q9IOMAN_u16)code : Q9_ERR_MEMFUL;
        return Q9IOMAN_E_NO_PATH_SLOTS;
    }
    devtab_prepare_static(statics, granted, desc.port);
    e->statics = statics;
    e->static_size = granted;

    code = q9ioman_68k_driver_call(b.driver + de.entry[Q9IOMAN_DRV_INIT], b.descriptor,
                                   statics, frame);
    if (code != 0) {
        q9ioman_68k_free(granted, statics);
        devtab_clear(e);
        q9ioman_68k_unbind(&b);
        *error = (Q9IOMAN_u16)code;
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }

    e->users = 1;
    e->state = Q9IOMAN_DEV_READY;
    *entry = e;
    *error = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_detach
// Description:  Removes one user of a device. The last user calls the driver term entry, then
//               the static storage and the three links are given back and the entry is freed.
// Parameter:    Q9IOMAN_DevEntry *table          device table
//               Q9IOMAN_u16 capacity             number of entries
//               Q9IOMAN_DevEntry *entry          entry returned by attach
//               Q9IOMAN_Addr frame               caller's register frame for the driver (or 0)
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_INVALID_ARGUMENT (entry
//                                                not in use), Q9IOMAN_E_BUSY (term failed)
//                                                or Q9IOMAN_E_BAD_MODULE
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_detach(Q9IOMAN_DevEntry *table, Q9IOMAN_u16 capacity,
                                  Q9IOMAN_DevEntry *entry, Q9IOMAN_Addr frame,
                                  Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevEntry *e;
    Q9IOMAN_DeviceBinding b;
    Q9IOMAN_DriverEntries de;
    Q9IOMAN_u16 i;
    Q9IOMAN_u32 code;
    const unsigned char *drv;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_PARAM;
    if (table == 0 || entry == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;

    e = 0;
    for (i = 0; i < capacity; ++i) {
        if (&table[i] == entry) {
            e = entry;
            break;
        }
    }
    if (e == 0 || e->state != Q9IOMAN_DEV_READY || e->users == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;

    if (e->users > 1) {
        e->users = (Q9IOMAN_u16)(e->users - 1);
        *error = 0;
        return Q9IOMAN_OK;
    }

    drv = (const unsigned char *)e->driver;
    if (q9ioman_68k_driver_entries(drv, q9ioman_68k_module_size(drv), &de) != Q9IOMAN_OK) {
        *error = Q9_ERR_BMID;
        return Q9IOMAN_E_BAD_MODULE;
    }
    e->state = Q9IOMAN_DEV_PREPARING;           // no new users while term runs
    code = q9ioman_68k_driver_call(e->driver + de.entry[Q9IOMAN_DRV_TERM], e->descriptor,
                                   e->statics, frame);
    if (code != 0) {
        e->state = Q9IOMAN_DEV_READY;           // the driver keeps the device
        *error = (Q9IOMAN_u16)code;
        return Q9IOMAN_E_BUSY;
    }

    q9ioman_68k_free(e->static_size, e->statics);
    b.descriptor = e->descriptor;
    b.manager = e->manager;
    b.driver = e->driver;
    q9ioman_68k_unbind(&b);
    devtab_clear(e);
    *error = 0;
    return Q9IOMAN_OK;
}
