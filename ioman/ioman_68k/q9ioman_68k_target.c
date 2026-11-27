//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_target.c
//
// Description:  Link between the 68k module entry (q9ioman_68k_entry.a) and the C code. Holds
//               the resident device table and file manager path table and routes every
//               service:
//               - Q$Attach / Q$Detach go to the device table.
//               - Q$Open / Q$Create try the registered backends first; a name "/dev..." that
//                 no backend owns is opened through the file manager of device "dev", a
//                 relative name on the data or execution directory of the caller.
//               - Q$ChgDir, Q$MakDir, Q$Delete and Q$Load go to q9ioman_68k_procio.c,
//                 Q$PErr, Q$IOQu and Q$IODel to q9ioman_68k_svc.c.
//               - Path services on numbers 33 .. 62 (also Q$Dup) go to the file manager, all
//                 others to the CPU-neutral manager.
//               On failure the Q9 error number is in D1.w of the frame.
// Owner:        cla / afoe
// Version:      0.17
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-24| 0.11| Device table, attach/detach and file manager paths                       | cla
// 26-11-26| 0.12| Relative names, Q$ChgDir/MakDir/Delete/Load/Dup, start of the system     | cla
// 26-11-26| 0.13| Q$PErr, Q$IOQu, Q$IODel; I/O queue woken after every service             | cla
// 26-11-26| 0.14| System start in the entry; the test build skips it                       | cla
// 26-11-26| 0.15| Device table in system memory, size from M$DevCnt of the init module     | cla
// 26-11-26| 0.16| Q$IOQu through registers (q9ioman_68k_ioqu_entry)                       | cla
// 26-11-26| 0.17| Absolute open/create: D1 and SR restored after the backend attempt       | cla
// 26-11-27| 0.18| Q$SGetSt                                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k.h"
#include "q9ioman_68k_pathdesc.h"
#include "q9ioman_68k_procio.h"
#include "q9ioman_68k_svc.h"
#include "q9ioman_68k_target.h"
#include "q9ioman_system.h"

#define TARGET_SG_CURPROC 0x4cUL    // system globals: current process descriptor
#define TARGET_PD_USER    0x14UL    // process descriptor: group/user

// Resident tables. The path table size has no U suffix (see Q9IOMAN_DEVPATH_COUNT); the device
// table comes from system memory at module start (q9ioman_68k_init).
static Q9IOMAN_DevEntry *target_devices;
static Q9IOMAN_u16 target_device_count;
static Q9IOMAN_DevPath target_paths[Q9IOMAN_DEVPATH_COUNT];
static Q9IOMAN_DevPathTable target_table;

// Implemented in q9ioman_68k_entry.a.
Q9IOMAN_Status q9ioman_68k_resolve_path(void *context, Q9IOMAN_u32 address, const char **path,
                                        Q9IOMAN_u32 *bytes_including_nul);

static Q9IOMAN_Status target_service(Q9IOMAN_u16 callcode, unsigned char *frame,
                                     Q9IOMAN_Manager *manager, const Q9IOMAN_Caller *callerp);

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devices
// Description:  Gives the resident device table (used by the test services).
// Parameter:    none
// Return:       Q9IOMAN_DevEntry *               first of q9ioman_68k_device_count() entries
//-------------------------------------------------------------------------------------------------
Q9IOMAN_DevEntry *q9ioman_68k_devices(void)
{
    return target_devices;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_device_count
// Description:  Number of entries of the device table.
// Parameter:    none
// Return:       Q9IOMAN_u16                      entries
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u16 q9ioman_68k_device_count(void)
{
    return target_device_count;
}

//-------------------------------------------------------------------------------------------------
// Function:     target_init_devcnt
// Description:  Number of device table entries: M$DevCnt of the init module, or
//               Q9IOMAN_TARGET_DEVICES_DEF if the module is missing or names 0 (as the reference
//               I/O manager does).
// Parameter:    none
// Return:       Q9IOMAN_u16                      entries, at least 1
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u16 target_init_devcnt(void)
{
    Q9IOMAN_LinkInfo info;
    const unsigned char *b;
    Q9IOMAN_u16 count;

    count = Q9IOMAN_TARGET_DEVICES_DEF;
    if (q9ioman_68k_link_info("init", &info) != 0)
        return count;
    b = (const unsigned char *)(info.module + Q9IOMAN_TARGET_INIT_DEVCNT);
    if (b[0] != 0 || b[1] != 0)
        count = (Q9IOMAN_u16)(((Q9IOMAN_u16)b[0] << 8) | b[1]);
    q9ioman_68k_unlink(info.module);
    return count;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_init
// Description:  Module start: initializes the resident manager, takes the device table from
//               system memory (size from the init module) and sets up both tables; a test
//               build also registers the test backend.
// Parameter:    none
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_init(void)
{
    Q9IOMAN_Status status;
    Q9IOMAN_Addr block;
    Q9IOMAN_u32 granted;
    Q9IOMAN_u16 count;

    status = q9ioman_system_init();
    if (status != Q9IOMAN_OK)
        return status;
    count = target_init_devcnt();
    block = 0;
    granted = 0;
    if (q9ioman_68k_alloc((Q9IOMAN_u32)count * Q9IOMAN_TARGET_DEV_SIZE, &block, &granted) != 0 ||
        block == 0)
        return Q9IOMAN_E_NO_PATH_SLOTS;
    target_devices = (Q9IOMAN_DevEntry *)block;
    target_device_count = count;
    q9ioman_68k_devtab_init(target_devices, target_device_count);
    target_table.slots = target_paths;
    target_table.slot_count = Q9IOMAN_DEVPATH_COUNT;
    target_table.devices = target_devices;
    target_table.device_count = target_device_count;
    q9ioman_68k_devpath_init(&target_table);
#ifdef Q9IOMAN_TEST_BACKEND
    status = q9ioman_68k_test_init(q9ioman_system_manager());
#endif
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_wants_start
// Description:  Tells the entry whether to start the system process (console and directories,
//               Q9IOMAN_StartSystem in q9ioman_68k_entry.a). The test build does not: there the
//               test program itself is the start program and counts the users of "term" and
//               "dd" from zero.
// Parameter:    -
// Return:       int                              1 = start the system process, 0 = do not
//-------------------------------------------------------------------------------------------------
int q9ioman_68k_wants_start(void)
{
#ifdef Q9IOMAN_TEST_BACKEND
    return 0;
#else
    return 1;
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     target_read_long
// Description:  Reads a big-endian long word from memory.
// Parameter:    Q9IOMAN_Addr address             address
// Return:       Q9IOMAN_u32                      value
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 target_read_long(Q9IOMAN_Addr address)
{
    const unsigned char *b = (const unsigned char *)address;

    return ((Q9IOMAN_u32)b[0] << 24) | ((Q9IOMAN_u32)b[1] << 16) |
           ((Q9IOMAN_u32)b[2] << 8) | (Q9IOMAN_u32)b[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     target_fail
// Description:  Stores the error number of a failed service in D1.w of the frame.
// Parameter:    unsigned char *frame             register frame
//               Q9IOMAN_Status status            failing status
//               Q9IOMAN_u16 error                Q9 error number, 0 = derive it from status
// Return:       Q9IOMAN_Status                   status (passed through)
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status target_fail(unsigned char *frame, Q9IOMAN_Status status,
                                  Q9IOMAN_u16 error)
{
    if (error == 0)
        error = q9ioman_status_to_error(status);
    q9ioman_frame_write16(frame, Q9IOMAN_R_D1 + 2, error);
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     target_device_service
// Description:  Q$Attach: A0 = device name (a leading '/' is skipped), D0.b = access mode;
//               returns the device table entry in A2. Q$Detach: A2 = device table entry.
// Parameter:    Q9IOMAN_u16 callcode             Q9_IO_ATTACH or Q9_IO_DETACH
//               unsigned char *frame             register frame
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing status
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status target_device_service(Q9IOMAN_u16 callcode, unsigned char *frame)
{
    Q9IOMAN_DevEntry *entry;
    Q9IOMAN_Status status;
    Q9IOMAN_u16 error;
    const char *name;

    error = 0;
    if (callcode == Q9_IO_DETACH) {
        entry = (Q9IOMAN_DevEntry *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A2);
        status = q9ioman_68k_detach(target_devices, target_device_count, entry,
                                    (Q9IOMAN_Addr)frame, &error);
        return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
    }
    name = (const char *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    if (name != 0 && *name == '/')
        ++name;
    entry = 0;
    status = q9ioman_68k_attach(target_devices, target_device_count, name,
                                (Q9IOMAN_u16)(q9ioman_frame_read32(frame, Q9IOMAN_R_D0) & 0xffUL),
                                (Q9IOMAN_Addr)frame, &entry, &error);
    if (status != Q9IOMAN_OK)
        return target_fail(frame, status, error);
    q9ioman_frame_write32(frame, Q9IOMAN_R_A2, (Q9IOMAN_u32)(Q9IOMAN_Addr)entry);
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_call
// Description:  Called by the service entries of the module for one I/O service. For path
//               services the entry has already put the system path number into D0.w.
// Parameter:    Q9IOMAN_u16 callcode             service number (Q9_IO_*)
//               unsigned char *frame             register frame of the caller (A5)
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_call(Q9IOMAN_u16 callcode, unsigned char *frame)
{
    Q9IOMAN_Manager *manager = q9ioman_system_manager();
    Q9IOMAN_Caller caller;
    Q9IOMAN_Status status;
    Q9IOMAN_Addr proc;
    Q9IOMAN_u16 error;

    if (callcode == Q9_IO_ATTACH || callcode == Q9_IO_DETACH)
        return target_device_service(callcode, frame);
    if (callcode == Q9_SVC_IODEL) {
        error = 0;
        status = q9ioman_68k_iodel(&target_table,
                                   (Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0),
                                   &error);
        return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
    }

    caller.id = 0;
    caller.user = 0;
    proc = (Q9IOMAN_Addr)target_read_long(TARGET_SG_CURPROC);
    if (proc != 0) {
        caller.id = (Q9IOMAN_u16)(target_read_long(proc) >> 16);
        caller.user = target_read_long(proc + TARGET_PD_USER);
    }
    error = 0;
    if (callcode == Q9_SVC_PERR) {
        q9ioman_68k_perr(&target_table, q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2),
                         q9ioman_frame_read16(frame, Q9IOMAN_R_D1 + 2), &caller);
        return Q9IOMAN_OK;
    }
    status = target_service(callcode, frame, manager, &caller);
    // The caller has left its file manager call: wake those queued behind it (Q$IOQu).
    q9ioman_68k_ioq_wake(caller.id);
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_ioqu_entry
// Description:  Q$IOQu from Q9IOMAN_IOQu (q9ioman_68k_entry.a), which takes the process from the
//               register D0.w: file managers call the service without a frame of its own. Like
//               the reference manager the caller first wakes the processes queued behind
//               itself, then waits for the given process.
// Parameter:    Q9IOMAN_u32 owner                process to wait for
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9ioman_68k_ioqu_entry(Q9IOMAN_u32 owner)
{
    Q9IOMAN_Addr proc;
    Q9IOMAN_u16 self;
    Q9IOMAN_u16 error;

    proc = (Q9IOMAN_Addr)target_read_long(TARGET_SG_CURPROC);
    if (proc == 0)
        return;
    self = (Q9IOMAN_u16)(target_read_long(proc) >> 16);
    q9ioman_68k_ioq_wake(self);
    error = 0;
    q9ioman_68k_ioqu((Q9IOMAN_u16)owner, self, &error);
}

//-------------------------------------------------------------------------------------------------
// Function:     target_service
// Description:  Name and path services, everything that may call a file manager.
// Parameter:    Q9IOMAN_u16 callcode             service number
//               unsigned char *frame             register frame of the caller
//               Q9IOMAN_Manager *manager         CPU-neutral manager
//               const Q9IOMAN_Caller *callerp    calling process
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing status
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status target_service(Q9IOMAN_u16 callcode, unsigned char *frame,
                                     Q9IOMAN_Manager *manager, const Q9IOMAN_Caller *callerp)
{
    Q9IOMAN_Caller caller;
    Q9IOMAN_Status status;
    Q9IOMAN_u16 path;
    Q9IOMAN_u16 error;
    const char *name;

    caller.id = callerp->id;
    caller.user = callerp->user;
    error = 0;
    if (callcode == Q9_IO_OPEN || callcode == Q9_IO_CREATE) {
        name = (const char *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
        if (name != 0 && *name == '/') {
            // A name no backend knows leaves the error in D1 and the carry in the frame; the
            // file manager reads D1 (Q$Create: attributes), so both get the caller's values back.
            Q9IOMAN_u32 d1 = q9ioman_frame_read32(frame, Q9IOMAN_R_D1);
            Q9IOMAN_u16 sr = q9ioman_frame_read16(frame, Q9IOMAN_R_SR);

            status = q9ioman_68k_dispatch(callcode, manager, frame, q9ioman_68k_resolve_path, 0);
            if (status != Q9IOMAN_E_NOT_FOUND)
                return status;
            q9ioman_frame_write32(frame, Q9IOMAN_R_D1, d1);
            q9ioman_frame_write16(frame, Q9IOMAN_R_SR, sr);
        }
        path = 0;
        status = q9ioman_68k_name_open(&target_table, name,
                                       (Q9IOMAN_u16)(q9ioman_frame_read32(frame, Q9IOMAN_R_D0) &
                                                     0xffUL),
                                       callcode == Q9_IO_CREATE, (Q9IOMAN_Addr)frame, &caller,
                                       &path, &error);
        if (status != Q9IOMAN_OK)
            return target_fail(frame, status, error);
        q9ioman_frame_write32(frame, Q9IOMAN_R_D0, path);
        return Q9IOMAN_OK;
    }
    if (callcode == Q9_IO_CHGDIR || callcode == Q9_IO_MAKDIR || callcode == Q9_IO_DELETE ||
        callcode == Q9_SVC_LOAD) {
        if (callcode == Q9_IO_CHGDIR)
            status = q9ioman_68k_chgdir(&target_table, (Q9IOMAN_Addr)frame, &caller, &error);
        else if (callcode == Q9_SVC_LOAD)
            status = q9ioman_68k_load(&target_table, (Q9IOMAN_Addr)frame, &caller, &error);
        else
            status = q9ioman_68k_name_service(&target_table,
                                              callcode == Q9_IO_MAKDIR ? Q9IOMAN_FM_MAKDIR
                                                                       : Q9IOMAN_FM_DELETE,
                                              (Q9IOMAN_Addr)frame, &caller, &error);
        return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
    }

    path = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
    if (callcode == Q9_IO_DUP) {
        status = q9ioman_68k_devpath_dup(&target_table, path, &error);
        return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
    }
    if (callcode == Q9_IO_SGETST) {
        // D0.w is already a system path number; backend paths have no path descriptor.
        status = q9ioman_68k_devpath_sgetst(&target_table, path, (Q9IOMAN_Addr)frame, &caller,
                                            &error);
        return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
    }
    if (!q9ioman_68k_is_devpath(path))
        return q9ioman_68k_dispatch(callcode, manager, frame, q9ioman_68k_resolve_path, 0);

    if (callcode == Q9_IO_CLOSE)
        status = q9ioman_68k_devpath_close(&target_table, path, (Q9IOMAN_Addr)frame, &caller,
                                           &error);
    else
        status = q9ioman_68k_devpath_call(&target_table, path, callcode, (Q9IOMAN_Addr)frame,
                                          &caller, &error);
    return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
}
