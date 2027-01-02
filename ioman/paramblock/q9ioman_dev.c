//-------------------------------------------------------------------------------------------------
// File:         q9ioman_dev.c
//
// Description:  Device binding and file manager calls shared by the I/O manager ports: bind a device (link descriptor, file manager and
//               driver), set up its device table entry with the static storage of file manager,
//               driver and logical unit, attach it through the file manager and detach it again;
//               calls into the file manager entries.
// Owner:        cla / afoe
// Version:      0.17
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
// 26-11-26| 0.13| Relative names, Q$ChgDir, Q$MakDir, Q$Delete, Q$Attach, Q$Detach; device users| cla
// 26-11-26| 0.14| Device cur_process: caller from attach until the next detach            | afoe
// 26-11-26| 0.15| Devices without a driver (pipe)                                          | afoe
// 26-11-27| 0.16| One static storage per file manager module, shared by its devices      | afoe
// 26-11-27| 0.17| Driver static storage shared by devices of one driver at one port;      | afoe
//         |     | logical unit storage shared by devices with the same unit as well       |
//---------+-----+--------------------------------------------------------------------------+------

#include "../../include/q9errno.h"
#include "q9ioman.h"
#include "../core/paths.h"
#include "../core/attachment.h"
#include "q9iosvc_32.h"
#include "q9selector.h"
#include "q9k_svcnum.h"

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
        return Q9_ERR_OK;
    *data = q9iox_alloc(m->data);
    if (*data == 0)
        return Q9_ERR_MEMFUL;
    return q9iox_initdata(m, *data);
}

//-------------------------------------------------------------------------------------------------
// Function:     fm_user
// Description:  Another device in the device list that uses the same file manager module (and so
//               the same static storage of the file manager).
// Parameter:    Q9IOX_State *st                  state
//               Q9_DevList *dev                  device table entry (not counted itself)
// Return:       Q9_DevList *                     such a device, or 0
//-------------------------------------------------------------------------------------------------
static Q9_DevList *fm_user(Q9IOX_State *st, Q9_DevList *dev)
{
    Q9_DevList *d;

    for (d = st->devices; d != 0; d = d->next) {
        if (d != dev && d->fm_module == dev->fm_module)
            return d;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     drv_user
// Description:  Another device in the device list that uses the same driver module at the same
//               port (and so the same static storage of the driver: one controller, or the pseudo
//               terminals of pkdvr, whose master and slave meet there).
// Parameter:    Q9IOX_State *st                  state
//               Q9_DevList *dev                  device table entry (not counted itself)
// Return:       Q9_DevList *                     such a device, or 0
//-------------------------------------------------------------------------------------------------
static Q9_DevList *drv_user(Q9IOX_State *st, Q9_DevList *dev)
{
    Q9_DevList *d;

    if (dev->drv_module == 0)
        return 0;
    for (d = st->devices; d != 0; d = d->next) {
        if (d != dev && d->drv_module == dev->drv_module && d->port == dev->port)
            return d;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     lu_user
// Description:  Another device in the device list that is the same logical unit: same driver, port
//               and unit number. Such devices share the static storage of the logical unit (as
//               with the existing I/O manager: the master and slave descriptors of a pkman pseudo
//               terminal meet there).
// Parameter:    Q9IOX_State *st                  state
//               Q9_DevList *dev                  device table entry (not counted itself)
// Return:       Q9_DevList *                     such a device, or 0
//-------------------------------------------------------------------------------------------------
static Q9_DevList *lu_user(Q9IOX_State *st, Q9_DevList *dev)
{
    Q9_DevList *d;

    for (d = st->devices; d != 0; d = d->next) {
        if (d != dev && d->drv_module == dev->drv_module && d->port == dev->port &&
            d->unit == dev->unit && d->unit_static != 0)
            return d;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     release
// Description:  Give back everything a device table entry holds: static storage (that of the file
//               manager and of the driver only when no other device in the list shares it), module
//               links and the entry itself. The entry is no longer (or not yet) in the device list.
// Parameter:    Q9IOX_State *st                  state
//               Q9_DevList *dev                  device table entry
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
static void release(Q9IOX_State *st, Q9_DevList *dev)
{
    if (dev->fm_module != 0 && dev->fm_globals != 0U && fm_user(st, dev) == 0)
        q9iox_free((void *)(uintptr_t)dev->fm_globals, dev->fm_module->data);
    if (dev->drv_module != 0 && dev->drv_globals != 0U && drv_user(st, dev) == 0)
        q9iox_free((void *)(uintptr_t)dev->drv_globals, dev->drv_module->data);
    if (dev->unit_static != 0 && lu_user(st, dev) == 0)
        q9iox_free((uint8_t *)dev->unit_static - dev->desc_module->share, dev->unit_static_size);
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
        return Q9_ERR_UNKSVC;
    table = (Q9_FmDispatch *)dev->fm_static;
    if (index >= table->count || table->entry[index] == 0)
        return Q9_ERR_UNKSVC;
    return q9iox_fmcall(table->entry[index], (void *)(uintptr_t)dev->fm_globals, block, arg);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_desc_name
// Description:  Name of the device descriptor module of a device (to attach it again).
// Parameter:    Q9_DevList *dev                  device table entry
// Return:       const char *                     zero-terminated module name
//-------------------------------------------------------------------------------------------------
const char *q9iox_desc_name(Q9_DevList *dev)
{
    return module_name(dev->desc_module);
}

//-------------------------------------------------------------------------------------------------
// Function:     fm_attach
// Description:  Call the attach entry of the file manager with an attach block of our own.
// Parameter:    Q9_DevList *dev                  device table entry
//               uint16_t mode                    access mode of the request
// Return:       uint32_t                         error number of the file manager
//-------------------------------------------------------------------------------------------------
static uint32_t fm_attach(Q9_DevList *dev, uint16_t mode)
{
    uint8_t block[Q9_IO_ATTACH_SIZE];

    memset(block, 0, sizeof(block));
    *(uint16_t *)(void *)(block + Q9_PB_CODE) = Q9_IO_ATTACH;
    *(uint16_t *)(void *)(block + Q9_PB_EDITION) = Q9IOX_EDITION_MIN;
    *(uint32_t *)(void *)(block + Q9_PB_PARAM_SIZE) = Q9_IO_ATTACH_SIZE;
    *(uint32_t *)(void *)(block + Q9_IO_ATTACH_NAME) =
        (uint32_t)(uintptr_t)module_name(dev->desc_module);
    *(uint16_t *)(void *)(block + Q9_IO_ATTACH_MODE) = mode;
    *(uint32_t *)(void *)(block + Q9_IO_ATTACH_DEV) = (uint32_t)(uintptr_t)dev;
    return q9iox_fm_call(dev, Q9_FM_ATTACH, block, dev);
}

static Q9_DevList *find_device(Q9IOX_State *st, const char *name, uint32_t len)
{
    for (Q9_DevList *d = st->devices; d != 0; d = d->next)
        if (q9_device_name_equal(name, len, module_name(d->desc_module)))
            return d;
    return 0;
}

// Only a linked selector can instantiate descriptors. Ordinary named opens
// still require a registered module. Never reserve a unit on a missing driver.
static uint32_t select_unit(Q9IOX_State *st, const Q9_ModuleHeader *source,
                            const Q9_DevDesc *dd, Q9_ModuleHeader **result)
{
    const unsigned limit = dd->reserved & 255U;
    char name[NAME_MAX + 1U];
    if (!limit || limit > 99 || dd->unit >= limit || !dd->drv_name ||
        source->size < 8 || source->name > source->size - 8)
        return Q9_ERR_BMID;
    const char *base = module_name(source);
    const unsigned room = source->size - 4 - source->name;
    unsigned prefix = 0;
    while (prefix < NAME_MAX - 2 && prefix + 3 < room && base[prefix])
        ++prefix;
    if (!prefix || base[prefix] || base[prefix+1] || base[prefix+2])
        return Q9_ERR_BMID;
    memcpy(name, base, prefix);
    Q9_ModuleHeader *driver = q9iox_link((const char *)source + dd->drv_name,
                                         Q9_MT_DEVDRVR << 8);
    if (!driver) return Q9_ERR_MNF;
    q9iox_unlink(driver);
    for (unsigned unit = dd->unit; unit < limit; ++unit) {
        unsigned n = prefix, number = unit + 1;
        if (number >= 10) name[n++] = '0' + number / 10;
        name[n++] = '0' + number % 10;
        name[n] = 0;
        if (find_device(st, name, n)) continue;
        Q9_ModuleHeader *selected = q9iox_link(name, Q9_MT_DEVDESC << 8);
        if (!selected) {
            Q9_ModuleHeader *copy = q9iox_alloc(source->size);
            if (!copy) return Q9_ERR_MEMFUL;
            memcpy(copy, source, source->size);
            memcpy((char *)copy + copy->name, name, n + 1);
            Q9_DevDesc *instance = (void *)((char *)copy + copy->exec);
            instance->unit = unit;
            instance->reserved = 0;
            uint32_t error = q9iox_publish(copy);
            if (error) {
                q9iox_free(copy, source->size);
                if (error != Q9_ERR_KWNMOD) return error;
            }
            selected = q9iox_link(name, Q9_MT_DEVDESC << 8);
            if (!selected) return Q9_ERR_MNF;
        }
        const Q9_DevDesc *entry = (const void *)((const char *)selected + selected->exec);
        if (entry->unit == unit && entry->port == dd->port && !entry->reserved &&
            entry->type == dd->type &&
            q9_device_name_equal((const char *)source + dd->fm_name,
                       q9iox_strlen((const char *)source + dd->fm_name),
                       (const char *)selected + entry->fm_name) &&
            entry->drv_name && q9_device_name_equal((const char *)source + dd->drv_name,
                q9iox_strlen((const char *)source + dd->drv_name),
                (const char *)selected + entry->drv_name)) {
            *result = selected;
            return Q9_ERR_OK;
        }
        q9iox_unlink(selected);
    }
    return Q9_ERR_MNF;
}

// A reference beyond the open paths is an explicit device hold. Resolve
// lookup and ensure here so applications never inspect device table memory.
uint32_t q9iox_hold(Q9IOX_State *st, const char *name, uint32_t len, uint16_t mode,
                    uint32_t me, Q9_DevList **dev)
{
    if (mode == Q9_IO_ATTACH_LOOKUP || mode == Q9_IO_ATTACH_ENSURE) {
        Q9_DevList *d = find_device(st, name, len);
        if (d && d->intended_users > d->use_count) {
            *dev = d;
            return Q9_ERR_OK;
        }
        if (mode == Q9_IO_ATTACH_LOOKUP)
            return Q9_ERR_MNF;
        mode = 3U;  // read/write
    }
    return q9iox_attach(st, name, len, mode, me, dev);
}

struct attachment {
    Q9IOX_State *state;
    Q9_ModuleHeader *descriptor;
    const Q9_DevDesc *options;
    Q9_DevList *device, **output;
    uint32_t caller;
    uint16_t mode;
};

static int attach_link(void *context, const char *name, unsigned type, void *result)
{
    (void)context;
    Q9_ModuleHeader **module = result;
    *module = q9iox_link(name, (uint16_t)(type << 8));
    return *module ? Q9_ERR_OK : Q9_ERR_MNF;
}

static int attach_prepare(void *context)
{
    struct attachment *start = context;
    Q9IOX_State *st = start->state;
    Q9_ModuleHeader *desc = start->descriptor;
    const Q9_DevDesc *dd = start->options;
    Q9_DevList *d = start->device = q9iox_alloc(sizeof(*d));
    void *block_start;
    if (!d) return Q9_ERR_MEMFUL;
    d->desc_module = desc;
    int error = q9_attachment_link_pair(attach_link, NULL,
        (const char *)desc + dd->fm_name, &d->fm_module,
        dd->drv_name ? (const char *)desc + dd->drv_name : NULL, &d->drv_module);
    if (error) return error;
    // Static storage: the globals pointer is the start of the block, the static pointer the
    // start plus the share offset of the module (for the file manager its dispatch table). The
    // file manager has one static storage for all its devices, set up and initialized with the
    // first one (as with the existing I/O manager; SPF keeps its global state there). Devices of
    // one driver at one port share the static storage of the driver; the logical unit has its
    // own per device.
    error = Q9_ERR_OK;
    if (fm_user(st, d) != 0) {
        d->fm_globals = fm_user(st, d)->fm_globals;
        d->fm_static = fm_user(st, d)->fm_static;
    } else {
        error = alloc_static(d->fm_module, &block_start);
        d->fm_globals = (uint32_t)(uintptr_t)block_start;
        d->fm_static = block_start != 0 ? (uint8_t *)block_start + d->fm_module->share : 0;
        if (error == Q9_ERR_OK && block_start != 0)
            error = q9iox_initcall((uint8_t *)d->fm_module + d->fm_module->exec, block_start);
    }
    d->port = dd->port;                 // needed to find a driver static storage to share
    if (error == Q9_ERR_OK && d->drv_module != 0 && drv_user(st, d) != 0) {
        d->drv_globals = drv_user(st, d)->drv_globals;
        d->drv_static = drv_user(st, d)->drv_static;
    } else if (error == Q9_ERR_OK && d->drv_module != 0) {
        error = alloc_static(d->drv_module, &block_start);
        d->drv_globals = (uint32_t)(uintptr_t)block_start;
        d->drv_static = block_start != 0 ? (uint8_t *)block_start + d->drv_module->share : 0;
    }
    d->unit = dd->unit;                 // needed to find a logical unit to share
    if (error == Q9_ERR_OK && lu_user(st, d) != 0) {
        d->unit_static_size = lu_user(st, d)->unit_static_size;
        d->unit_static = lu_user(st, d)->unit_static;
    } else if (error == Q9_ERR_OK) {
        d->unit_static_size = desc->data;
        error = alloc_static(desc, &block_start);
        d->unit_static = block_start != 0 ? (uint8_t *)block_start + desc->share : 0;
    }
    if (error) return error;
    d->sync = 0U;                       // not used by file managers (see the contract)
    d->mode = dd->mode;
    d->pd_size = dd->pd_size < sizeof(Q9_PathCom) ? (uint16_t)sizeof(Q9_PathCom) : dd->pd_size;
    d->type = dd->type;
    d->dev_class = dd->dev_class;
    // The device lock is a kernel lock of its own; file managers queue on it through
    // Q$AcqLk. The embedded record stays empty (observed with the existing I/O manager).
    d->lock_id = q9iox_crlk();
    if (d->lock_id == 0) return Q9_ERR_MEMFUL;
    d->intended_users = 1U;
    d->cur_process = start->caller;

    return Q9_ERR_OK;
}

static int attach_start(void *context)
{
    struct attachment *start = context;
    return fm_attach(start->device, start->mode);
}

static void attach_publish(void *context)
{
    struct attachment *start = context;
    Q9IOX_State *st = start->state;
    Q9_DevList *d = start->device;
    d->next = st->devices;
    if (st->devices) st->devices->prev = d;
    st->devices = d;
    *start->output = d;
}

static void attach_discard(void *context)
{
    struct attachment *start = context;
    if (start->device) release(start->state, start->device);
    else q9iox_unlink(start->descriptor);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_attach
// Description:  Find an attached device by its descriptor name or attach it: link the device
//               descriptor, its file manager and driver (if the descriptor names one), allocate their static storage, fill the
//               device table entry and call the attach entry of the file manager.
// Parameter:    Q9IOX_State *st                  state
//               const char *name                 device name (not terminated)
//               uint32_t len                     its length
//               uint16_t mode                    access mode of the request
//               uint32_t me                      process ID of the caller: kept in
//                                                Q9_DevList.cur_process from the attach entry on
//                                                until the next detach (as the existing I/O
//                                                manager does)
//               Q9_DevList **dev                 receives the device table entry
// Return:       uint32_t                         error number
//-------------------------------------------------------------------------------------------------
uint32_t q9iox_attach(Q9IOX_State *st, const char *name, uint32_t len, uint16_t mode,
                      uint32_t me, Q9_DevList **dev)
{
    char buf[NAME_MAX + 1U];
    Q9_DevList *d;
    Q9_ModuleHeader *desc;
    const Q9_DevDesc *dd;
    uint32_t error;

    *dev = NULL;
    d = find_device(st, name, len);
    if (d != 0) {
        if (d->intended_users == UINT16_MAX) return Q9_ERR_DEVBSY;
        uint32_t previous_caller = d->cur_process;
        ++d->intended_users;
        d->cur_process = me;
        error = fm_attach(d, mode);
        if (error != Q9_ERR_OK) {
            --d->intended_users;
            d->cur_process = previous_caller;
            return error;
        }
        *dev = d;
        return Q9_ERR_OK;
    }
    if (len == 0U || len > NAME_MAX)
        return Q9_ERR_MNF;
    memcpy(buf, name, len);
    buf[len] = '\0';

    desc = q9iox_link(buf, (uint16_t)(Q9_MT_DEVDESC << 8));
    if (desc == 0)
        return Q9_ERR_MNF;
    dd = (const Q9_DevDesc *)(const void *)((const uint8_t *)desc + desc->exec);
    if ((dd->reserved & 0xff00U) == Q9_SELECTOR_TAG) {
        Q9_ModuleHeader *selected = 0;
        error = select_unit(st, desc, dd, &selected);
        q9iox_unlink(desc);
        if (error) return error;
        desc = selected;
        dd = (const void *)((const char *)desc + desc->exec);
    }
    static const struct q9_attachment_ops ops = {
        attach_prepare, attach_start, attach_publish, attach_discard
    };
    struct attachment start = {
        .state=st, .descriptor=desc, .options=dd, .output=dev, .caller=me, .mode=mode
    };
    return q9_attachment_start(&ops, &start);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9iox_detach
// Description:  Give back one user of a device: the file manager sees the detach, the user count
//               (intended_users) goes down and Q9_DevList.cur_process is cleared. With no user and no open path left the device ends:
//               it leaves the device list and its storage and module links are released. A
//               device without users but with open paths keeps one user (QErr$DevBsy).
// Parameter:    Q9IOX_State *st                  state
//               Q9_DevList *dev                  device table entry
// Return:       uint32_t                         error number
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
    dev->cur_process = 0U;

    if (dev->intended_users > 0U)
        --dev->intended_users;
    if (dev->intended_users != 0U)
        return error;
    if (dev->paths != 0) {
        dev->intended_users = 1U;
        return Q9_ERR_DEVBSY;
    }
    if (dev->prev != 0)
        dev->prev->next = dev->next;
    else if (st->devices == dev)
        st->devices = dev->next;
    if (dev->next != 0)
        dev->next->prev = dev->prev;
    release(st, dev);
    return error;
}
