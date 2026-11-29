//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_pathdesc.c
//
// Description:  Paths served by a 68k file manager module.
//               Open:  reserve a slot, attach the device, allocate and fill the descriptor,
//                      chain it into the device's path list, call the file manager's open or
//                      create entry. A failure undoes everything done so far.
//               Call:  refresh caller and frame in the descriptor, call the file manager entry.
//               Close: set the user count to 0, call the close entry, then release.
//               Descriptor fields are written byte by byte, so the code also runs on a 64-bit
//               test host; the path list is searched through the slots, never through the
//               32-bit addresses stored in the descriptors.
// Owner:        cla / afoe
// Version:      0.15
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Name entries on an attached device, Q$Dup, close with several users;      | cla
// 26-11-26| 0.11| Q$GetStt SS_OPT and SS_DEVNM answered here                                | cla
// 26-11-26| 0.12| File manager calls pass their service number; SS_DEVNM not forwarded     | cla
// 26-11-26| 0.13| Path busy: wait for PD_CPR, free it after the call (reference manager)   | cla
// 26-11-27| 0.14| Q$SGetSt: SS_OPT and SS_DEVNM on a system path number (reference)       | cla
// 26-11-28| 0.15| Read/ReadLn need mode 5, Write/WritLn mode 2, else E$BMode (reference)  | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k_pathdesc.h"

// Service number of file manager table entry 0 (Q$Create); entry n serves number $83 + n.
#define PD_FM_FIRST 0x83UL

//-------------------------------------------------------------------------------------------------
// Function:     pd_set16 / pd_set32 / pd_get32
// Description:  Big-endian access to descriptor and static storage fields.
// Parameter:    Q9IOMAN_Addr base                start of the memory block
//               Q9IOMAN_u32 at                   byte offset
//               Q9IOMAN_u32 value                value to store (set functions)
// Return:       void / Q9IOMAN_u32 value read
//-------------------------------------------------------------------------------------------------
static void pd_set16(Q9IOMAN_Addr base, Q9IOMAN_u32 at, Q9IOMAN_u32 value)
{
    unsigned char *b = (unsigned char *)base;

    b[at] = (unsigned char)(value >> 8);
    b[at + 1] = (unsigned char)value;
}

static void pd_set32(Q9IOMAN_Addr base, Q9IOMAN_u32 at, Q9IOMAN_u32 value)
{
    pd_set16(base, at, value >> 16);
    pd_set16(base, at + 2, value & 0xffffUL);
}

static Q9IOMAN_u32 pd_get32(Q9IOMAN_Addr base, Q9IOMAN_u32 at)
{
    const unsigned char *b = (const unsigned char *)base;

    return ((Q9IOMAN_u32)b[at] << 24) | ((Q9IOMAN_u32)b[at + 1] << 16) |
           ((Q9IOMAN_u32)b[at + 2] << 8) | (Q9IOMAN_u32)b[at + 3];
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_is_devpath
// Description:  Tells whether a system path number belongs to a file manager path.
// Parameter:    Q9IOMAN_u16 path                 system path number
// Return:       int                              1 if in 33 .. 62, else 0
//-------------------------------------------------------------------------------------------------
int q9ioman_68k_is_devpath(Q9IOMAN_u16 path)
{
    return path >= Q9IOMAN_DEVPATH_FIRST &&
           path < Q9IOMAN_DEVPATH_FIRST + Q9IOMAN_DEVPATH_COUNT;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_init
// Description:  Marks all slots of a path table as free.
// Parameter:    Q9IOMAN_DevPathTable *table      path table (null is ignored)
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9ioman_68k_devpath_init(Q9IOMAN_DevPathTable *table)
{
    Q9IOMAN_DevPath *slots;
    Q9IOMAN_DevPath *s;
    Q9IOMAN_u16 i;

    if (table == 0 || table->slots == 0)
        return;
    slots = table->slots;
    for (i = 0; i < table->slot_count; ++i) {
        s = &slots[i];
        s->pd = 0;
        s->device = 0;
        s->state = Q9IOMAN_DEV_FREE;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_manager_entry
// Description:  Address of one file manager entry of a device, 0 if the manager has none.
// Parameter:    const Q9IOMAN_DevEntry *device   device table entry
//               Q9IOMAN_u16 index                table index (service number - $83)
// Return:       Q9IOMAN_Addr                     entry address or 0
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Addr pd_manager_entry(const Q9IOMAN_DevEntry *device, Q9IOMAN_u16 index)
{
    Q9IOMAN_ManagerEntries entries;
    const unsigned char *fm = (const unsigned char *)device->manager;

    if (index >= Q9IOMAN_MANAGER_ENTRIES)
        return 0;
    if (q9ioman_68k_manager_entries(fm, q9ioman_68k_module_size(fm), &entries) != Q9IOMAN_OK)
        return 0;
    return entries.entry[index] == 0 ? 0 : device->manager + entries.entry[index];
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_set_caller
// Description:  Stores the calling process and its register frame in a descriptor.
// Parameter:    Q9IOMAN_Addr pd                  path descriptor
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
// Return:       void
//-------------------------------------------------------------------------------------------------
static void pd_set_caller(Q9IOMAN_Addr pd, Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller)
{
    pd_set16(pd, Q9IOMAN_PD_CPROC, caller->id);
    pd_set16(pd, Q9IOMAN_PD_LPROC, caller->id);
    pd_set32(pd, Q9IOMAN_PD_FRAME, (Q9IOMAN_u32)frame);
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_fm_call
// Description:  Calls a file manager entry for a path as the reference manager does: while
//               another process is inside a call on the same path (PD_CPR set, e.g. a path
//               shared through Q$Fork or Q$Dup), the caller waits for it with Q$IOQu; then the
//               path is marked with the caller for the time of the call (PD_CPR, PD_LProc,
//               frame) and PD_CPR is freed afterwards. File managers rely on PD_CPR being set
//               only during a call: RBF waits on it for record locks of other paths. An owner
//               that no longer exists (killed inside a call) is replaced.
// Parameter:    Q9IOMAN_Addr pd                  path descriptor
//               Q9IOMAN_Addr entry               file manager entry
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u32 callcode             service run
// Return:       Q9IOMAN_u32                      0 or the Q9 error number
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 pd_fm_call(Q9IOMAN_Addr pd, Q9IOMAN_Addr entry, Q9IOMAN_Addr frame,
                              const Q9IOMAN_Caller *caller, Q9IOMAN_u32 callcode)
{
    Q9IOMAN_u16 owner;
    Q9IOMAN_u16 code;
    Q9IOMAN_u32 result;
    int gone;

    for (;;) {
        owner = (Q9IOMAN_u16)(pd_get32(pd, Q9IOMAN_PD_CPROC) >> 16);
        if (owner == 0 || owner == caller->id)
            break;
        gone = 0;
        code = q9ioman_68k_wait_owner(owner, caller->id, &gone);
        if (code != 0)
            return code;
        if (gone)
            break;
    }
    pd_set_caller(pd, frame, caller);
    result = q9ioman_68k_fm_call(entry, pd, frame, callcode);
    if ((Q9IOMAN_u16)(pd_get32(pd, Q9IOMAN_PD_CPROC) >> 16) == caller->id)
        pd_set16(pd, Q9IOMAN_PD_CPROC, 0);
    return result;
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_copy_options
// Description:  Copies the initialization table of the device descriptor into the option
//               area of the path descriptor (at most 128 bytes).
// Parameter:    Q9IOMAN_Addr pd                  path descriptor
//               Q9IOMAN_Addr descriptor          device descriptor module
// Return:       void
//-------------------------------------------------------------------------------------------------
static void pd_copy_options(Q9IOMAN_Addr pd, Q9IOMAN_Addr descriptor)
{
    Q9IOMAN_DeviceDesc desc;
    const unsigned char *src;
    unsigned char *dst;
    Q9IOMAN_u32 n;
    Q9IOMAN_u32 i;

    src = (const unsigned char *)descriptor;
    dst = (unsigned char *)pd + Q9IOMAN_PD_OPTIONS;
    if (q9ioman_68k_parse_descriptor(src, q9ioman_68k_module_size(src), &desc) != Q9IOMAN_OK)
        return;
    n = (Q9IOMAN_u32)desc.option_size;
    if (n > Q9IOMAN_PD_OPTION_MAX)
        n = Q9IOMAN_PD_OPTION_MAX;
    src = src + desc.options_offset;
    for (i = 0; i < n; ++i)
        dst[i] = src[i];
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_chain_remove
// Description:  Takes a descriptor out of its device's path list. The list head is in the
//               driver's static storage; a predecessor is looked up among the slots.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_DevPath *slot            slot of the descriptor to remove
// Return:       void
//-------------------------------------------------------------------------------------------------
static void pd_chain_remove(Q9IOMAN_DevPathTable *table, Q9IOMAN_DevPath *slot)
{
    Q9IOMAN_DevPath *slots = table->slots;
    Q9IOMAN_Addr statics = slot->device->statics;
    Q9IOMAN_u32 self = (Q9IOMAN_u32)slot->pd;
    Q9IOMAN_u32 next = pd_get32(slot->pd, Q9IOMAN_PD_NEXT);
    Q9IOMAN_DevPath *s;
    Q9IOMAN_u16 i;

    if (pd_get32(statics, Q9IOMAN_DEV_PATHS_OFF) == self) {
        pd_set32(statics, Q9IOMAN_DEV_PATHS_OFF, next);
        return;
    }
    for (i = 0; i < table->slot_count; ++i) {
        s = &slots[i];
        if (s->pd == 0 || s->device != slot->device || s == slot)
            continue;
        if (pd_get32(s->pd, Q9IOMAN_PD_NEXT) == self) {
            pd_set32(s->pd, Q9IOMAN_PD_NEXT, next);
            return;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_release
// Description:  Undoes an open: unchains and frees the descriptor, detaches the device and
//               frees the slot. Works for half-opened slots as well.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_DevPath *slot            slot to release
//               Q9IOMAN_Addr frame               caller's register frame
// Return:       void
//-------------------------------------------------------------------------------------------------
static void pd_release(Q9IOMAN_DevPathTable *table, Q9IOMAN_DevPath *slot, Q9IOMAN_Addr frame)
{
    Q9IOMAN_u16 ignored;

    if (slot->pd != 0) {
        pd_chain_remove(table, slot);
        q9ioman_68k_free(Q9IOMAN_PD_SIZE, slot->pd);
    }
    if (slot->device != 0)
        q9ioman_68k_detach(table->devices, table->device_count, slot->device, frame, &ignored);
    slot->pd = 0;
    slot->device = 0;
    slot->state = Q9IOMAN_DEV_FREE;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_open
// Description:  Opens or creates a path on a device through its file manager.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               const char *device               name starting with the device name (no '/')
//               Q9IOMAN_u16 mode                 access mode
//               int create                       nonzero: create entry, else open entry
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *path                receives the system path number
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_devpath_open(Q9IOMAN_DevPathTable *table, const char *device,
                                        Q9IOMAN_u16 mode, int create, Q9IOMAN_Addr frame,
                                        const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *path,
                                        Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevEntry *dev;
    Q9IOMAN_Status status;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_PARAM;
    if (table == 0 || table->slots == 0 || device == 0 || caller == 0 || path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    dev = 0;
    status = q9ioman_68k_attach(table->devices, table->device_count, device, mode, frame,
                                &dev, error);
    if (status != Q9IOMAN_OK)
        return status;
    return q9ioman_68k_devpath_run(table, dev, mode,
                                   create ? Q9IOMAN_FM_CREATE : Q9IOMAN_FM_OPEN, frame, caller,
                                   path, error);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_run
// Description:  Builds a path descriptor on an attached device and calls one name entry of the
//               file manager (create, open, make directory, change directory, delete). The
//               caller hands over one user of the device: on failure the device is detached
//               again. Open and create keep the path; for the other entries the descriptor is
//               released at once and the device stays attached on success (change directory
//               keeps that user for the new directory).
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_DevEntry *dev            attached device
//               Q9IOMAN_u16 mode                 access mode
//               Q9IOMAN_u16 fm_index             file manager entry (Q9IOMAN_FM_*)
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *path                receives the system path number (open, create)
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_devpath_run(Q9IOMAN_DevPathTable *table, Q9IOMAN_DevEntry *dev,
                                       Q9IOMAN_u16 mode, Q9IOMAN_u16 fm_index,
                                       Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                       Q9IOMAN_u16 *path, Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevPath *slots;
    Q9IOMAN_DevPath *slot;
    Q9IOMAN_Addr pd;
    Q9IOMAN_Addr entry;
    Q9IOMAN_u32 granted;
    Q9IOMAN_u32 code;
    Q9IOMAN_u32 i;
    Q9IOMAN_u16 limit;
    Q9IOMAN_u16 n;
    Q9IOMAN_u16 ignored;
    unsigned char *bytes;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_PARAM;
    if (table == 0 || table->slots == 0 || dev == 0 || caller == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;

    slots = table->slots;
    limit = table->slot_count < Q9IOMAN_DEVPATH_COUNT ? table->slot_count
                                                      : Q9IOMAN_DEVPATH_COUNT;
    slot = 0;
    for (n = 0; n < limit; ++n) {
        slot = &slots[n];
        if (slot->state == Q9IOMAN_DEV_FREE)
            break;
    }
    if (n == limit) {
        q9ioman_68k_detach(table->devices, table->device_count, dev, frame, &ignored);
        *error = Q9_ERR_PTHFUL;
        return Q9IOMAN_E_NO_PATH_SLOTS;
    }
    slot->state = Q9IOMAN_DEV_PREPARING;
    slot->pd = 0;
    slot->device = dev;

    pd = 0;
    granted = 0;
    code = q9ioman_68k_alloc(Q9IOMAN_PD_SIZE, &pd, &granted);
    if (code != 0 || pd == 0) {
        pd_release(table, slot, frame);
        *error = code != 0 ? (Q9IOMAN_u16)code : Q9_ERR_MEMFUL;
        return Q9IOMAN_E_NO_PATH_SLOTS;
    }

    bytes = (unsigned char *)pd;
    for (i = 0; i < Q9IOMAN_PD_SIZE; ++i)
        bytes[i] = 0;
    pd_set16(pd, Q9IOMAN_PD_NUMBER, (Q9IOMAN_u32)(Q9IOMAN_DEVPATH_FIRST + n));
    bytes[Q9IOMAN_PD_MODE] = (unsigned char)mode;
    pd_set32(pd, Q9IOMAN_PD_DEVICE, (Q9IOMAN_u32)(Q9IOMAN_Addr)dev);
    pd_set32(pd, Q9IOMAN_PD_USER, caller->user);
    pd_set16(pd, Q9IOMAN_PD_COUNT, 1);
    pd_copy_options(pd, dev->descriptor);

    // New paths go to the head of the device's list.
    pd_set32(pd, Q9IOMAN_PD_NEXT, pd_get32(dev->statics, Q9IOMAN_DEV_PATHS_OFF));
    pd_set32(dev->statics, Q9IOMAN_DEV_PATHS_OFF, (Q9IOMAN_u32)pd);
    slot->pd = pd;

    entry = pd_manager_entry(dev, fm_index);
    code = entry == 0 ? Q9_ERR_UNKSVC
                      : pd_fm_call(pd, entry, frame, caller, PD_FM_FIRST + fm_index);
    if (code != 0) {
        pd_release(table, slot, frame);
        *error = (Q9IOMAN_u16)code;
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    if (fm_index != Q9IOMAN_FM_CREATE && fm_index != Q9IOMAN_FM_OPEN) {
        // Name operation done: drop the descriptor, keep the device user.
        pd_chain_remove(table, slot);
        q9ioman_68k_free(Q9IOMAN_PD_SIZE, slot->pd);
        slot->pd = 0;
        slot->device = 0;
        slot->state = Q9IOMAN_DEV_FREE;
        *error = 0;
        return Q9IOMAN_OK;
    }

    slot->state = Q9IOMAN_DEV_READY;
    if (path != 0)
        *path = (Q9IOMAN_u16)(Q9IOMAN_DEVPATH_FIRST + n);
    *error = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_lookup
// Description:  Finds the open slot of a system path number.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
// Return:       Q9IOMAN_DevPath *                slot, or 0 if the path is not open
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_DevPath *pd_lookup(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path)
{
    Q9IOMAN_DevPath *slots;
    Q9IOMAN_DevPath *s;
    Q9IOMAN_u16 index;

    if (table == 0 || table->slots == 0 || !q9ioman_68k_is_devpath(path))
        return 0;
    index = (Q9IOMAN_u16)(path - Q9IOMAN_DEVPATH_FIRST);
    if (index >= table->slot_count)
        return 0;
    slots = table->slots;
    s = &slots[index];
    return s->state == Q9IOMAN_DEV_READY ? s : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     pd_answer_status
// Description:  The part of Q$GetStt the I/O manager answers itself before the file manager is
//               called: SS_OPT copies the option section of the path descriptor, SS_DEVNM the
//               device name (descriptor module name, zero-terminated) into the caller's buffer
//               (A0). The file managers rely on this and only add their own fields.
// Parameter:    Q9IOMAN_DevPath *slot            open path
//               Q9IOMAN_Addr frame               caller's register frame
// Return:       void
//-------------------------------------------------------------------------------------------------
static void pd_answer_status(Q9IOMAN_DevPath *slot, Q9IOMAN_Addr frame)
{
    const unsigned char *src;
    unsigned char *dst;
    Q9IOMAN_u32 code;
    Q9IOMAN_u32 i;

    code = pd_get32(frame, Q9IOMAN_FRAME_D1) & 0xffffUL;
    dst = (unsigned char *)(Q9IOMAN_Addr)pd_get32(frame, Q9IOMAN_FRAME_A0);
    if (dst == 0)
        return;
    if (code == Q9IOMAN_SS_OPT) {
        src = (const unsigned char *)slot->pd + Q9IOMAN_PD_OPTIONS;
        for (i = 0; i < Q9IOMAN_PD_OPTION_MAX; ++i)
            dst[i] = src[i];
    } else if (code == Q9IOMAN_SS_DEVNM) {
        src = (const unsigned char *)slot->device->descriptor;
        src = src + pd_get32(slot->device->descriptor, Q9IOMAN_MOD_NAME);
        for (i = 0; i < Q9IOMAN_DEVNM_MAX - 1 && src[i] != 0; ++i)
            dst[i] = src[i];
        dst[i] = 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_call
// Description:  Forwards Seek, Read, Write, ReadLn, WritLn, GetStt or SetStt to the file
//               manager. Results go back through the caller's register frame.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
//               Q9IOMAN_u16 callcode             service number ($88 .. $8E)
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_devpath_call(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                        Q9IOMAN_u16 callcode, Q9IOMAN_Addr frame,
                                        const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevPath *slot;
    Q9IOMAN_Addr entry;
    Q9IOMAN_u32 code;
    unsigned char need;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_BPNUM;
    slot = pd_lookup(table, path);
    if (slot == 0 || caller == 0)
        return Q9IOMAN_E_INVALID_PATH;

    // A transfer needs the matching access mode of the open (reference manager: E$BMode
    // before the file manager is called).
    need = 0;
    if (callcode == Q9IOMAN_IO_READ || callcode == Q9IOMAN_IO_READLN)
        need = Q9IOMAN_MODE_READ;
    else if (callcode == Q9IOMAN_IO_WRITE || callcode == Q9IOMAN_IO_WRITLN)
        need = Q9IOMAN_MODE_WRITE;
    if (need != 0 && (((const unsigned char *)slot->pd)[Q9IOMAN_PD_MODE] & need) == 0) {
        *error = Q9_ERR_BMODE;
        return Q9IOMAN_E_WRONG_MODE;
    }

    entry = 0;
    if (callcode >= 0x88U && callcode <= 0x8eU)
        entry = pd_manager_entry(slot->device, (Q9IOMAN_u16)(callcode - 0x83U));
    if (entry == 0) {
        *error = Q9_ERR_UNKSVC;
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    if (callcode == Q9IOMAN_IO_GETSTT) {
        pd_answer_status(slot, frame);
        // SS_DEVNM is answered completely here; file managers do not know it.
        if ((pd_get32(frame, Q9IOMAN_FRAME_D1) & 0xffffUL) == Q9IOMAN_SS_DEVNM) {
            *error = 0;
            return Q9IOMAN_OK;
        }
    }
    code = pd_fm_call(slot->pd, entry, frame, caller, callcode);
    *error = (Q9IOMAN_u16)code;
    return code == 0 ? Q9IOMAN_OK : Q9IOMAN_E_UNSUPPORTED_OPERATION;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_sgetst
// Description:  Q$SGetSt: Q$GetStt on a system path number, as the reference manager does it.
//               Only SS_OPT and SS_DEVNM are known, both answered here; the file manager is
//               not called, any other code is E$UnkSvc. SS_OPT is allowed only to the super
//               user (group/user 0) and the process that opened the path (PD_OWN).
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
//               Q9IOMAN_Addr frame               caller's register frame (D1.w code, A0 buffer)
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_devpath_sgetst(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                          Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                          Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevPath *slot;
    Q9IOMAN_u32 code;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_BPNUM;
    slot = pd_lookup(table, path);
    if (slot == 0 || caller == 0)
        return Q9IOMAN_E_INVALID_PATH;
    code = pd_get32(frame, Q9IOMAN_FRAME_D1) & 0xffffUL;
    if (code != Q9IOMAN_SS_OPT && code != Q9IOMAN_SS_DEVNM) {
        *error = Q9_ERR_UNKSVC;
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    if (code == Q9IOMAN_SS_OPT && caller->user != 0 &&
        caller->user != pd_get32(slot->pd, Q9IOMAN_PD_USER)) {
        *error = Q9_ERR_PERMIT;
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    pd_answer_status(slot, frame);
    *error = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_close
// Description:  Closes a file manager path. The user count in the descriptor is set to 0
//               first: file managers finish a path (and give back devices they attached
//               themselves) only when no user is left. The slot is released even if the
//               close entry reports an error.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_devpath_close(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                         Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                         Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevPath *slot;
    Q9IOMAN_Addr entry;
    Q9IOMAN_u32 code;
    Q9IOMAN_u16 count;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_BPNUM;
    slot = pd_lookup(table, path);
    if (slot == 0 || caller == 0)
        return Q9IOMAN_E_INVALID_PATH;

    count =(Q9IOMAN_u16)(pd_get32(slot->pd, Q9IOMAN_PD_COUNT) >> 16);
    if (count > 1) {
        // Further users (Q$Dup) keep the path open.
        pd_set16(slot->pd, Q9IOMAN_PD_COUNT, (Q9IOMAN_u32)(count - 1));
        *error = 0;
        return Q9IOMAN_OK;
    }
    code = 0;
    entry = pd_manager_entry(slot->device, Q9IOMAN_FM_CLOSE);
    if (entry != 0) {
        pd_set16(slot->pd, Q9IOMAN_PD_COUNT, 0);
        code = pd_fm_call(slot->pd, entry, frame, caller, PD_FM_FIRST + Q9IOMAN_FM_CLOSE);
    }
    pd_release(table, slot, frame);
    *error = (Q9IOMAN_u16)code;
    return code == 0 ? Q9IOMAN_OK : Q9IOMAN_E_UNSUPPORTED_OPERATION;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devpath_dup
// Description:  Q$Dup on a file manager path: one more user of the same descriptor. The caller
//               stores the system path number in a second word of the process path table.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_devpath_dup(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                       Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevPath *slot;
    Q9IOMAN_u16 count;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_BPNUM;
    slot = pd_lookup(table, path);
    if (slot == 0)
        return Q9IOMAN_E_INVALID_PATH;
    count = (Q9IOMAN_u16)(pd_get32(slot->pd, Q9IOMAN_PD_COUNT) >> 16);
    if (count == 0xffffU) {
        *error = Q9_ERR_PTHFUL;
        return Q9IOMAN_E_NO_PATH_SLOTS;
    }
    pd_set16(slot->pd, Q9IOMAN_PD_COUNT, (Q9IOMAN_u32)(count + 1));
    *error = 0;
    return Q9IOMAN_OK;
}
