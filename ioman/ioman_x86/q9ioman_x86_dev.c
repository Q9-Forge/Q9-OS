//-------------------------------------------------------------------------------------------------
// File:         q9ioman_x86_dev.c
//
// Description:  Devices of the x86 I/O manager: bind a device (link descriptor, file manager and
//               driver), set up its device table entry with the static storage of file manager,
//               driver and logical unit, attach it through the file manager and detach it again;
//               calls into the file manager entries.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-25| 0.11| Named constants instead of numbers (service records, editions, devtype)  | cla
// 26-11-26| 0.12| Kernel lock for the device (Q$CrLk), path lock prepared like a kernel lock| cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_x86.h"
#include "q9iosvc_x86.h"
#include "q9x86_svcnum.h"

#define ERR_OK      0U
#define ERR_MEMFUL  0xCFU       // no memory
#define ERR_UNKSVC  0xD0U       // unknown service (file manager has no such entry)
#define ERR_MNF     0xDDU       // module not found
#define ERR_BMID    0xCDU       // bad module
#define NAME_MAX    32U         // longest device name

#define LOCK_RING   0x4CU       // kernel lock record: an empty waiter ring points to record - 0x4C

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_lock_init
// Description:  Prepare an embedded lock record the way the kernel builds a free one: its own
//               address, no owner, an empty waiter ring.
// Parameter:    Q9_Lock *lock                    lock record
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
void q9iox_lock_init(Q9_Lock *lock)
{
    struct Q9_ProcDesc *head = (struct Q9_ProcDesc *)(void *)((uint8_t *)lock - LOCK_RING);

    lock->id = lock;
    lock->owner = 0;
    lock->queue_next = head;
    lock->queue_prev = head;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_equal
// Description:  Compare a device name (not terminated) with a module name, ignoring case.
// Parameter:    const char *a                    device name
//               uint32_t len                     its length
//               const char *b                    NUL-terminated module name
// Return:       int                              1 when equal
//-------------------------------------------------------------------------------------------------
static int name_equal(const char *a, uint32_t len, const char *b)
{
    uint32_t i;

    for (i = 0U; i < len; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z')
            y = (char)(y - 'A' + 'a');
        if (y == '\0' || x != y)
            return 0;
    }
    return b[len] == '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     module_name
// Description:  Name of a module.
// Parameter:    const Q9_ModuleHeader *m         module
// Return:       const char *                     NUL-terminated name
//-------------------------------------------------------------------------------------------------
static const char *module_name(const Q9_ModuleHeader *m)
{
    return (const char *)m + m->name;
}

//-------------------------------------------------------------------------------------------------
// Function:     alloc_static
// Description:  Allocate and initialize the static storage of a module (Q$InitData).
// Parameter:    Q9_ModuleHeader *m               module
//               void **data                      receives the storage (0 when the module needs
//                                                none)
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
static uint32_t alloc_static(Q9_ModuleHeader *m, void **data)
{
    *data = 0;
    if (m->data == 0U)
        return ERR_OK;
    *data = q9iox_alloc(m->data);
    if (*data == 0)
        return ERR_MEMFUL;
    return q9iox_initdata(m, *data);
}

//-------------------------------------------------------------------------------------------------
// Function:     release
// Description:  Give back everything a device table entry holds: static storage, module links and
//               the entry itself.
// Parameter:    Q9_DevList *dev                  device table entry
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void release(Q9_DevList *dev)
{
    if (dev->fm_module != 0)
        q9iox_free(dev->fm_static, dev->fm_module->data);
    if (dev->drv_module != 0)
        q9iox_free(dev->drv_static, dev->drv_module->data);
    q9iox_free(dev->unit_static, dev->unit_static_size);
    q9iox_unlink(dev->drv_module);
    q9iox_unlink(dev->fm_module);
    q9iox_unlink(dev->desc_module);
    if (dev->lock_id != 0)
        q9iox_dellk(dev->lock_id);
    q9iox_free(dev, sizeof(Q9_DevList));
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_fm_call
// Description:  Call one entry of the file manager of a device.
// Parameter:    Q9_DevList *dev                  device table entry
//               uint32_t index                   entry (Q9_FM_*)
//               void *block                      parameter block of the caller
//               void *arg                        path descriptor, or the entry for attach/detach
// Return:       uint32_t                         error number; Q9_ERR_UNKSVC when the file manager
//                                                has no such entry
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_fm_call(Q9_DevList *dev, uint32_t index, void *block, void *arg)
{
    Q9_FmDispatch *table;

    if (dev->fm_static == 0)
        return ERR_UNKSVC;
    table = (Q9_FmDispatch *)(void *)((uint8_t *)dev->fm_static + dev->fm_module->share);
    if (index >= table->count || table->entry[index] == 0)
        return ERR_UNKSVC;
    return q9iox_fmcall(table->entry[index], (void *)(uintptr_t)dev->fm_globals, block, arg);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_attach
// Description:  Find an attached device by its descriptor name or attach it: link the device
//               descriptor, its file manager and driver, allocate their static storage, fill the
//               device table entry and call the attach entry of the file manager.
// Parameter:    Q9IOX_State *st                  state
//               const char *name                 device name (not terminated)
//               uint32_t len                     its length
//               uint16_t mode                    access mode of the request
//               Q9_DevList **dev                 receives the device table entry
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_attach(Q9IOX_State *st, const char *name, uint32_t len, uint16_t mode,
                      Q9_DevList **dev)
{
    char buf[NAME_MAX + 1U];
    Q9_DevList *d;
    Q9_ModuleHeader *desc;
    const Q9_DevDesc *dd;
    uint8_t block[Q9_IO_ATTACH_SIZE];
    uint32_t error;

    for (d = st->devices; d != 0; d = d->next) {
        if (name_equal(name, len, module_name(d->desc_module))) {
            *dev = d;
            return ERR_OK;
        }
    }
    if (len == 0U || len > NAME_MAX)
        return ERR_MNF;
    memcpy(buf, name, len);
    buf[len] = '\0';

    desc = q9iox_link(buf, (uint16_t)(Q9_MT_DEVDESC << 8));
    if (desc == 0)
        return ERR_MNF;
    dd = (const Q9_DevDesc *)(const void *)((const uint8_t *)desc + desc->exec);
    d = q9iox_alloc(sizeof(Q9_DevList));
    if (d == 0) {
        q9iox_unlink(desc);
        return ERR_MEMFUL;
    }
    d->desc_module = desc;
    d->fm_module = q9iox_link((const char *)desc + dd->fm_name, (uint16_t)(Q9_MT_FILEMAN << 8));
    d->drv_module = q9iox_link((const char *)desc + dd->drv_name, (uint16_t)(Q9_MT_DEVDRVR << 8));
    if (d->fm_module == 0 || d->drv_module == 0) {
        release(d);
        return ERR_MNF;
    }
    error = alloc_static(d->fm_module, &d->fm_static);
    if (error == ERR_OK)
        error = alloc_static(d->drv_module, &d->drv_static);
    if (error == ERR_OK) {
        d->unit_static_size = desc->data;
        error = alloc_static(desc, &d->unit_static);
    }
    if (error != ERR_OK) {
        release(d);
        return error;
    }

    d->sync = 0U;                       // not used by file managers (see the contract)
    d->port = dd->port;
    d->unit = dd->unit;
    d->mode = dd->mode;
    d->pd_size = dd->pd_size < sizeof(Q9_PathCom) ? (uint16_t)sizeof(Q9_PathCom) : dd->pd_size;
    d->type = dd->type;
    d->dev_class = dd->dev_class;
    d->fm_globals = (uint32_t)(uintptr_t)d->fm_static + d->fm_module->dbias;
    d->drv_globals = (uint32_t)(uintptr_t)d->drv_static + d->drv_module->dbias;
    // The device lock is a kernel lock of its own; file managers queue on it through
    // Q$AcqLk. The embedded record stays empty (observed with the existing I/O manager).
    d->lock_id = q9iox_crlk();
    if (d->lock_id == 0) {
        release(d);
        return ERR_MEMFUL;
    }
    d->intended_users = 1U;

    // attach through the file manager with an attach block of our own
    memset(block, 0, sizeof(block));
    *(uint16_t *)(void *)(block + Q9_PB_CODE) = Q9_IO_ATTACH;
    *(uint16_t *)(void *)(block + Q9_PB_EDITION) = Q9IOX_EDITION_MIN;
    *(uint32_t *)(void *)(block + Q9_PB_PARAM_SIZE) = Q9_IO_ATTACH_SIZE;
    *(uint32_t *)(void *)(block + Q9_IO_ATTACH_NAME) = (uint32_t)(uintptr_t)module_name(desc);
    *(uint16_t *)(void *)(block + Q9_IO_ATTACH_MODE) = mode;
    *(uint32_t *)(void *)(block + Q9_IO_ATTACH_DEV) = (uint32_t)(uintptr_t)d;
    error = q9iox_fm_call(d, Q9_FM_ATTACH, block, d);
    if (error != ERR_OK) {
        release(d);
        return error;
    }
    d->next = st->devices;
    if (st->devices != 0)
        st->devices->prev = d;
    st->devices = d;
    *dev = d;
    return ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_detach
// Description:  Detach a device without open paths: call the detach entry of the file manager,
//               remove the entry from the device list and release it.
// Parameter:    Q9IOX_State *st                  state
//               Q9_DevList *dev                  device table entry
// Return:       uint32_t                         error number of the file manager
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_detach(Q9IOX_State *st, Q9_DevList *dev)
{
    uint8_t block[Q9_IO_DETACH_SIZE];
    uint32_t error;

    memset(block, 0, sizeof(block));
    *(uint16_t *)(void *)(block + Q9_PB_CODE) = Q9_IO_DETACH;
    *(uint16_t *)(void *)(block + Q9_PB_EDITION) = Q9IOX_EDITION_MIN;
    *(uint32_t *)(void *)(block + Q9_PB_PARAM_SIZE) = Q9_IO_DETACH_SIZE;
    *(uint32_t *)(void *)(block + Q9_IO_DETACH_DEV) = (uint32_t)(uintptr_t)dev;
    error = q9iox_fm_call(dev, Q9_FM_DETACH, block, dev);

    if (dev->prev != 0)
        dev->prev->next = dev->next;
    else if (st->devices == dev)
        st->devices = dev->next;
    if (dev->next != 0)
        dev->next->prev = dev->prev;
    release(dev);
    return error;
}
