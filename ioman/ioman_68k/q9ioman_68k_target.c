//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_target.c
//
// Description:  Link between the 68k module entry (q9ioman_68k_entry.a) and the C code. Holds
//               the resident device table and file manager path table and routes every
//               service:
//               - Q$Attach / Q$Detach go to the device table.
//               - Q$Open / Q$Create try the registered backends first; a name "/dev..." that
//                 no backend owns is opened through the file manager of device "dev".
//               - Path services on numbers 33 .. 62 go to the file manager, all others to the
//                 CPU-neutral manager.
//               On failure the Q9 error number is in D1.w of the frame.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-24| 0.11| Device table, attach/detach and file manager paths                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k.h"
#include "q9ioman_68k_pathdesc.h"
#include "q9ioman_68k_target.h"
#include "q9ioman_system.h"

#define TARGET_SG_CURPROC 0x4cUL    // system globals: current process descriptor
#define TARGET_PD_USER    0x14UL    // process descriptor: group/user

// Resident tables. Their sizes have no U suffix (see Q9IOMAN_DEVPATH_COUNT).
static Q9IOMAN_DevEntry target_devices[Q9IOMAN_TARGET_DEVICES];
static Q9IOMAN_DevPath target_paths[Q9IOMAN_DEVPATH_COUNT];
static Q9IOMAN_DevPathTable target_table;

// Implemented in q9ioman_68k_entry.a.
Q9IOMAN_Status q9ioman_68k_resolve_path(void *context, Q9IOMAN_u32 address, const char **path,
                                        Q9IOMAN_u32 *bytes_including_nul);

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_devices
// Description:  Gives the resident device table (used by the test services).
// Parameter:    none
// Return:       Q9IOMAN_DevEntry *               first of Q9IOMAN_TARGET_DEVICES entries
//-------------------------------------------------------------------------------------------------
Q9IOMAN_DevEntry *q9ioman_68k_devices(void)
{
    return target_devices;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_init
// Description:  Module start: initializes the resident manager and both tables; a test build
//               also registers the test backend.
// Parameter:    none
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_init(void)
{
    Q9IOMAN_Status status;

    status = q9ioman_system_init();
    if (status != Q9IOMAN_OK)
        return status;
    q9ioman_68k_devtab_init(target_devices, Q9IOMAN_TARGET_DEVICES);
    target_table.slots = target_paths;
    target_table.slot_count = Q9IOMAN_DEVPATH_COUNT;
    target_table.devices = target_devices;
    target_table.device_count = Q9IOMAN_TARGET_DEVICES;
    q9ioman_68k_devpath_init(&target_table);
#ifdef Q9IOMAN_TEST_BACKEND
    status = q9ioman_68k_test_init(q9ioman_system_manager());
#endif
    return status;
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
        status = q9ioman_68k_detach(target_devices, Q9IOMAN_TARGET_DEVICES, entry,
                                    (Q9IOMAN_Addr)frame, &error);
        return status == Q9IOMAN_OK ? status : target_fail(frame, status, error);
    }
    name = (const char *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    if (name != 0 && *name == '/')
        ++name;
    entry = 0;
    status = q9ioman_68k_attach(target_devices, Q9IOMAN_TARGET_DEVICES, name,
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
    Q9IOMAN_u16 path;
    Q9IOMAN_u16 error;
    const char *name;

    if (callcode == Q9_IO_ATTACH || callcode == Q9_IO_DETACH)
        return target_device_service(callcode, frame);

    caller.id = 0;
    caller.user = 0;
    proc = (Q9IOMAN_Addr)target_read_long(TARGET_SG_CURPROC);
    if (proc != 0) {
        caller.id = (Q9IOMAN_u16)(target_read_long(proc) >> 16);
        caller.user = target_read_long(proc + TARGET_PD_USER);
    }
    error = 0;

    if (callcode == Q9_IO_OPEN || callcode == Q9_IO_CREATE) {
        status = q9ioman_68k_dispatch(callcode, manager, frame, q9ioman_68k_resolve_path, 0);
        name = (const char *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
        if (status != Q9IOMAN_E_NOT_FOUND || name == 0 || *name != '/')
            return status;
        path = 0;
        status = q9ioman_68k_devpath_open(&target_table, name + 1,
                                          (Q9IOMAN_u16)(q9ioman_frame_read32(frame,
                                                                             Q9IOMAN_R_D0) &
                                                        0xffUL),
                                          callcode == Q9_IO_CREATE, (Q9IOMAN_Addr)frame,
                                          &caller, &path, &error);
        if (status != Q9IOMAN_OK)
            return target_fail(frame, status, error);
        q9ioman_frame_write32(frame, Q9IOMAN_R_D0, path);
        return Q9IOMAN_OK;
    }

    path = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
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
